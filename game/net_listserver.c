/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The session and the list server (listclient.h; docs/MULTIPLAYER.md, "The list server"): which
   list servers are asked, the session's sockets lent to its client, this machine's server announced, the Hosting Test
   made by the list server and the router's ports. */

#include "net.h"

#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "listclient.h"
#include "listfile.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netgate.h"
#include "netmet.h"
#include "plat.h"
#include "port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- which list servers ---- */

/* "listserver=127.0.0.1:P/Q,[::1]:P/Q" (test): the list servers of a test run, their two ports. */
char g_test_listserver[160];

/* The game's own matchmaker, closed: the default of every player's file, never asked, its name not even looked up. */
static const char k_closed_matchmaker[] = "match.rfactor.net";

static int g_has_v6; /* the machine has an IPv6 address the Internet reaches (a test run: the loopback's) */

int internet_v6(void) {
    return g_has_v6;
}

static int test_places(ListPlace *place, int n) {
    char text[160], *item, *end;
    str_copy(text, sizeof(text), g_test_listserver);
    for (item = text; item && *item && n < LISTCLIENT_PLACES; item = end) {
        char *second;
        end = strchr(item, ',');
        if (end) *end++ = 0;
        second = strchr(item, '/');
        if (second) *second++ = 0;
        if (!na_parse(item, &place[n].at[0]) || !na_loopback(&place[n].at[0])) continue;
        place[n].at[1] = place[n].at[0];
        place[n].at[1].port = (unsigned short)(second ? atoi(second) : place[n].at[0].port - 1);
        n++;
    }
    return n;
}

/* Multiplayer.ini's own matchmaker (Alternate Matchmaker Address, Matchmaker UDP Port and TCP Port, the second one used
   in UDP too): a place the player chose, asked beside the project's list servers. Often a community's matchmaker of the
   game, which speaks another language and never answers: nobody waits for it. Its name is looked up once in a run,
   found or not: the frame waits for the name server. */
static int own_places(ListPlace *place) {
    static char looked_up[sizeof(g_matchmaker)];
    static PlatAddr address;
    static int found;
    if (!g_matchmaker[0] || strcasecmp(g_matchmaker, k_closed_matchmaker) == 0) return 0;
    if (strcasecmp(g_matchmaker, looked_up) != 0) {
        str_copy(looked_up, sizeof(looked_up), g_matchmaker);
        found = resolve_host(g_matchmaker, &address);
        net_say("net: list server: \"%s\" (Alternate Matchmaker Address) %s", g_matchmaker,
                found ? "is asked too, beside the project's" : "is not found");
    }
    if (!found) return 0;
    place->at[0] = place->at[1] = address;
    place->at[0].port = (unsigned short)g_matchmaker_port[0];
    place->at[1].port = (unsigned short)g_matchmaker_port[1];
    return 1;
}

static int place_there(const ListPlace *place, int n, const PlatAddr *a) {
    int k;
    for (k = 0; k < n && !na_eq(&place[k].at[0], a); k++) {}
    return k < n;
}

/* The signed file's, after the n first ones. */
static int file_places(ListPlace *place, int n) {
    const ListFile *f = listfile_now();
    int k;
    for (k = 0; k < f->lists && n < LISTCLIENT_PLACES; k++) {
        if (!addr_usable(&f->list[k][0]) || place_there(place, n, &f->list[k][0])) continue;
        place[n].at[0] = f->list[k][0];
        place[n].at[1] = f->list[k][1];
        n++;
    }
    return n;
}

static int g_by_file; /* the signed file is asked (not in a test run that names its list servers) */

/* The player's own place first, then the project's: the first one alone would leave a player whose file names a
   matchmaker of another language without any list. */
static void places_choose(void) {
    ListPlace place[LISTCLIENT_PLACES];
    static int said;
    int n;
    memset(place, 0, sizeof(place));
    g_by_file = !(g_loop_only && g_test_listserver[0]);
    if (g_by_file) listfile_ask(thread_now_s());
    n = own_places(place);
    n = g_by_file ? file_places(place, n) : test_places(place, n);
    listclient_places(place, n);
    if (!n && !listfile_awaited() && !said++) net_say("net: list server: no address is known: the LAN, the favourites, the servers seen and the addresses typed only");
}

/* ---- the sockets lent ---- */

static int lent(int socket) {
    if (socket == LC_TEST) return g_rsock;
    if (socket == LC_SESSION) return g_sock;
    return g_role == NET_ROLE_HOST ? g_qsock : g_lsock;
}

static int io_speaks(int socket, int v6) {
    int s = lent(socket);
    return s >= 0 && (v6 ? g_has_v6 && (plat_udp_families(s) & 2) : (plat_udp_families(s) & 1));
}

static void io_send(int socket, const PlatAddr *to, const uint8_t *data, int size) {
    send_raw(lent(socket), to, data, size);
}

static void io_random(void *out, size_t n) {
    plat_random(out, n);
}

static void io_log(const char *line) {
    net_say("%s", line);
}

static void io_peer(int socket, const PlatAddr *player) {
    rdv_peer(player, socket == LC_SESSION);
}

static void io_met(const PlatAddr *session) {
    rdv_answered(session, "the list server");
}

/* The list server's client started, once, when the multiplayer first needs the Internet (the list, a server, the
   Hosting Test); nothing is sent before one of them asks it. */
void internet_start(void) {
    static const ListClientIo io = {.speaks = io_speaks, .send = io_send, .row = list_server_row, .live = list_server_live,
                                    .gone = list_server_gone, .peer = io_peer, .met = io_met, .introducer = intro_mine,
                                    .sign = netmet_sign_announce, .random = io_random, .log = io_log};
    PlatAddr gateway, local;
    if (!port_on(PORT_INTERNET_LIST) || !plat_net_available()) return;
    if (!listclient_started()) {
        identity_make();
        if (g_loop_only) na_set_loopback(&g_bind, 0);
        g_has_v6 = v6_on() && (g_loop_only || plat_net_gateway6(&gateway, &local));
        if (v6_on() && !g_has_v6) net_say("net: ipv6: this machine has no IPv6 address the Internet reaches: IPv4 alone");
        netmet_start(io_log, g_loop_only);
        listclient_start(&io, g_identity, port_value(PORT_NAT_KEEPALIVE));
    }
    places_choose();
}

/* ---- this machine's server announced ---- */

static void announced_record(ListRecord *r) {
    NetGateResult gate;
    memset(r, 0, sizeof(*r));
    netgate_result(&gate);
    memcpy(r->sid, g_si.sid, LIST_SID);
    memcpy(r->key, g_si.key, LIST_KEY);
    memcpy(r->identity, g_identity, 32);
    r->flags = (uint8_t)((g_si.bits & NET_SI_PASSWORD ? LIST_F_PASSWORD : 0) | (g_si.bits & NET_SI_DEDICATED ? LIST_F_DEDICATED : 0) |
                         (g_si.bits & NET_SI_AUTODOWNLOADS ? LIST_F_DOWNLOADS : 0));
    r->platforms = (uint8_t)((int)port_value(PORT_ACCEPT_PLATFORMS) & 7);
    r->players = g_si.players;
    r->max_players = g_si.max_players;
    r->session = g_si.session;
    r->way = g_si.way;
    r->way6 = g_si.way6;
    r->game_port = g_si.public_port ? g_si.public_port : g_si.game_port;
    r->query_port = gate.state == NETGATE_OPEN ? gate.ext_port[1] : 0;
    str_copy(r->name, sizeof(r->name), g_si.name);
    str_copy(r->track, sizeof(r->track), g_si.track);
    str_copy(r->rfm, sizeof(r->rfm), g_si.rfm);
}

/* The server's sockets say nothing to the list server before its Hosting Test is over (so long at most): a router that
   lets in whoever was spoken to would make the test lie. */
#define TEST_FIRST 12.0
static double g_opened;

/* Twice a second: the record of this server as it is now; what did not change sends nothing. A server nobody can reach
   (a symmetric NAT in IPv4, no IPv6, no port opened) is not shown. */
void announce_frame(double now) {
    static double next;
    ListRecord record;
    int hidden = g_symmetric && g_reach != 2 && !g_has_v6;
    if (!listclient_started() || g_qsock < 0) return;
    if (g_opened <= 0) g_opened = now;
    if (g_reach < 2 && now - g_opened < TEST_FIRST) return;
    if (now < next && now > next - 1.0) return;
    next = now + 0.5;
    build_si();
    announced_record(&record);
    listclient_announce(hidden ? 0 : &record, now);
    if (!hidden) netmet_host_frame(now, rdv_punch_met);
}

/* This server closes: the list server told while its socket is still open. */
void announce_over(double now) {
    listclient_announce(0, now);
    netmet_host_over();
    g_opened = 0;
}

/* ---- the Hosting Test (spec_multijoueur 3.3): the game's matchmaker connected back to the host's ports; here the list
   server sends to them, from a port that never spoke to this machine ---- */

#define TEST_PROBES 2.5 /* the probes come within so long once the list server took the test */
#define TEST_WAIT 8.0   /* and it answers within so long, or not at all */

int g_rsock = -1, g_reach, g_reach6; /* 0 none, 1 under way, 2 reachable, 3 not reachable, 4 unknown */
static int g_reach_page;
static double g_reach_t0, g_reach_asked[2];
static uint16_t g_reach_port[2];

static int port_of(int sock) {
    PlatAddr a;
    return sock >= 0 && plat_udp_local(sock, &a) == 0 ? a.port : 0;
}

static int my_query_port(void) {
    return port_of(g_qsock >= 0 ? g_qsock : g_tsock[1]);
}

int my_game_port(void) {
    return port_of(g_role == NET_ROLE_HOST ? g_sock : g_tsock[0]);
}

void net_host_ports(int *game, int *query) {
    int host = g_role == NET_ROLE_HOST;
    if (game) *game = host ? my_game_port() : 0;
    if (query) *query = host ? my_query_port() : 0;
}

/* The network settings' Hosting Test (APP_BUTTON_TESTFIREWALL): as a server would be, the two ports opened (the router
   asked with ~Router Port), then reached from outside; the game's three texts. */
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
        g_tsock[k] = plat_udp_open(&at, v6_on() ? PLAT_UDP_BOTH : 0);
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

/* The test begun: the two ports as the Internet should reach them (the router's mapping, else the same numbers: a
   forward made by hand; IPv6's are this machine's own), asked from a socket of its own, so that the probes find no way
   the test itself opened. */
void reach_start(int from_page) {
    PlatAddr any;
    NetGateResult gate;
    uint16_t own[2] = {(uint16_t)my_game_port(), (uint16_t)my_query_port()};
    memset(&any, 0, sizeof(any));
    if (g_loop_only) na_set_loopback(&any, 0);
    if (g_rsock < 0) g_rsock = plat_udp_open(&any, v6_on() ? PLAT_UDP_BOTH : 0);
    netgate_result(&gate);
    g_reach_port[0] = gate.state == NETGATE_OPEN ? gate.ext_port[0] : own[0];
    g_reach_port[1] = gate.state == NETGATE_OPEN ? gate.ext_port[1] : own[1];
    g_reach = g_reach6 = 1;
    g_reach_page = from_page;
    g_reach_t0 = thread_now_s();
    g_reach_asked[0] = g_reach_asked[1] = 0;
    listclient_moved(LC_TEST);
    listclient_test(g_reach_port, own);
    net_say("net: hosting test: UDP %u and %u to be reached by the list server", g_reach_port[0], g_reach_port[1]);
}

/* A family's outcome so far: 0 still waited for, else 2 reachable, 3 not, 4 unknown. */
static int reach_of(int v6, double now, ListClientTest *test) {
    ListClientState state;
    int nobody;
    listclient_test_state(v6, test);
    listclient_state(&state);
    nobody = (!state.places && !listfile_awaited()) || !io_speaks(LC_TEST, v6) || now - g_reach_t0 > TEST_WAIT;
    if (test->got[0] && test->got[1]) return 2;
    if (!test->asked) return nobody ? 4 : 0;
    if (g_reach_asked[v6] <= 0) g_reach_asked[v6] = now;
    return now - g_reach_asked[v6] > TEST_PROBES ? 3 : 0;
}

/* The game's texts. */
static const char *reach_text(int outcome) {
    return outcome == 2   ? "Your connection should work with rFactor"
           : outcome == 3 ? "Please verify that your firewall is setup correctly"
                          : "Could not determine the status of your connection";
}

static void reach_say(const char *family, int outcome, const ListClientTest *test, const char *why) {
    net_say("net: hosting test%s: %s (game port %s, query port %s)%s", family, reach_text(outcome), test->got[0] ? "reached" : "not reached",
        test->got[1] ? "reached" : "not reached", why);
}

/* The settings' test without a server is over: its ports and its router's mapping given back. */
static void test_ports_close(void) {
    int k;
    for (k = 0; k < 2; k++) {
        if (g_tsock[k] >= 0) plat_udp_close(g_tsock[k]);
        g_tsock[k] = -1;
    }
    netgate_close(thread_now_s());
}

static void asker_close(void) {
    if (g_rsock >= 0) plat_udp_close(g_rsock);
    g_rsock = -1;
    listclient_moved(LC_TEST);
}

/* The outcome of both families. The page shows the better one: a player of either reaches the server directly then. A
   server that cannot be reached is joined by a rendezvous, and registers with the open servers the list server named. */
static void reach_done(int v4, int v6, const ListClientTest test[2]) {
    NetGateResult gate;
    int best;
    netgate_result(&gate);
    /* with nobody to confirm it, the router is taken at its word, unless it is itself behind another one */
    if (v4 == 4 && gate.state == NETGATE_OPEN && !gate.double_nat) v4 = 2;
    if (v6 == 4 && gate.state6 == NETGATE_OPEN) v6 = 2;
    g_reach = v4;
    g_reach6 = g_has_v6 ? v6 : 0;
    reach_say("", v4, &test[0], v4 == 2 && !test[0].got[0] ? ": the router opened them" : v4 == 4 ? ": no list server answered" : "");
    if (g_has_v6)
        reach_say(" (IPv6)", v6, &test[1],
                  v6 == 2 && !test[1].got[0] ? ": the router opened its firewall" : v6 == 4 ? ": no list server answered" : "");
    best = v4 == 2 || g_reach6 == 2 ? 2 : v4 == 3 || g_reach6 == 3 ? 3 : 4;
    if (g_reach_page) apps_set_message(reach_text(best));
    listclient_test_over();
    asker_close();
    if (g_role != NET_ROLE_HOST) {
        test_ports_close();
        return;
    }
    if (v4 == 2 && gate.state == NETGATE_OPEN && gate.ext_port[0] != my_game_port()) g_public_port = gate.ext_port[0];
    if (v4 != 2) intro_register();
}

void reach_frame(double now) {
    ListClientTest test[2];
    int v4, v6;
    if (g_reach != 1) return;
    v4 = reach_of(0, now, &test[0]);
    v6 = reach_of(1, now, &test[1]);
    if (v4 && v6) reach_done(v4, v6, test);
}

/* The session closes: the test with it. */
void reach_over(void) {
    listclient_test_over();
    if (g_tsock[0] >= 0 || g_tsock[1] >= 0) test_ports_close();
    asker_close();
    g_reach = g_reach6 = 0;
}

/* ---- the frame ---- */

int g_gate_asked, g_gate_done; /* the router asked for this server's ports, its answer had */

/* The router asked at a server's opening (~Router Port, the creation page's box), then the hosting test. */
void gate_log(const char *line) {
    net_say("%s", line);
}

static void gate_frame(double now) {
    NetGateResult gate;
    netgate_frame(now);
    if (!(g_role == NET_ROLE_HOST || g_tsock[0] >= 0) || !g_gate_asked || g_gate_done) return;
    netgate_result(&gate);
    if (gate.state == NETGATE_WORKING) return;
    g_gate_done = 1;
    if (gate.state == NETGATE_OPEN && gate.double_nat) net_say("net: the router opened the ports, but it is behind another NAT: the hosting test decides");
    reach_start(g_role != NET_ROLE_HOST);
}

/* The Hosting Test's own sockets read: the list server's answers, its probes. */
static void test_sockets_in(double now) {
    static const int k_as[3] = {LC_TEST, LC_SESSION, LC_QUERY};
    uint8_t d[1500];
    PlatAddr from;
    int s, n, guard;
    for (s = 0; s < 3; s++) {
        int sock = s == 0 ? g_rsock : g_tsock[s - 1];
        for (guard = 0; sock >= 0 && guard < 16 && (n = net_recv(sock, &from, d, sizeof(d))) > 0; guard++)
            listclient_input(k_as[s], &from, d, n, now);
    }
}

/* The file asked again from time to time while it serves (a server open for days, a list looked at for hours), and
   what a newer one changes. */
static void places_frame(double now) {
    if (listfile_frame()) {
        places_choose();
        list_permanent_ask();
    }
    if (g_by_file && (g_role == NET_ROLE_HOST || list_open())) listfile_ask(now);
}

void ways_frame(double now) {
    places_frame(now);
    test_sockets_in(now);
    listclient_frame(now);
    gate_frame(now);
    reach_frame(now);
    introductions_frame(now);
    rdv_frame(now);
}
