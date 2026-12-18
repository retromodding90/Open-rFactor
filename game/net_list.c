/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's server list (spec_multijoueur 3.2; docs/MULTIPLAYER.md, "The list server"):
   the LAN's servers, the favourites, the servers seen and met, those the list server names; each asked directly for its
   information, by a rendezvous when its router lets nobody in. */

#include "net.h"

#include "common.h"
#include "fsutil.h"
#include "listclient.h"
#include "listfile.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netmet.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- the Internet list's rows ---- */

/* The first server shown after the list opened: the time it took and where its address came from. */
void list_shown(int k) {
    if (g_list_first || g_list_t0 <= 0) return;
    g_list_first = 1;
    net_say("net: list: the first server shown %.0f ms after the list opened (its address from %s)", (thread_now_s() - g_list_t0) * 1000.0,
        k_lq_name[g_list[k].source]);
}

/* An answer's address taken off the queue: 1 and what the queue knew of it. */
int lq_take(const PlatAddr *from, ListQuery *asked) {
    int k;
    for (k = 0; k < g_lq_n; k++) {
        if (!addr_eq(&g_lq[k].a, from)) continue;
        *asked = g_lq[k];
        g_lq[k] = g_lq[--g_lq_n];
        return 1;
    }
    return 0;
}

static void lq_drop(int k) {
    g_lq[k] = g_lq[--g_lq_n];
}

static int lq_find(const PlatAddr *a) {
    int k;
    for (k = 0; k < g_lq_n && !addr_eq(&g_lq[k].a, a); k++) {
    }
    return k;
}

/* An address to ask for its server's information; 1 it is in the queue (its place: lq_find). */
int list_query(const PlatAddr *a, int source) {
    int k;
    if (!a->port || (g_loop_only && !na_loopback(a))) return 0;
    for (k = 0; k < g_list_n; k++) {
        if (g_list[k].pend_t <= 0 && addr_eq(&g_list[k].qaddr, a)) return 0;
    }
    if (lq_find(a) < g_lq_n) return 1;
    if (g_lq_n >= LIST_MOST || !LIST_ROOM(g_lq, g_lq_cap, g_lq_n + 1)) return 0;
    memset(&g_lq[g_lq_n], 0, sizeof(g_lq[0]));
    g_lq[g_lq_n].a = *a;
    g_lq[g_lq_n].source = source;
    g_lq_n++;
    return 1;
}

/* The row of a server of the list server's, by its identifier and its key; g_list_n none. */
static int row_of_who(const ListWho *who) {
    int k;
    for (k = 0; k < g_list_n; k++) {
        const NetServerInfo *si = &g_list[k].si;
        if (memcmp(si->sid, who->sid, LIST_SID) == 0 && memcmp(si->key, who->key, LIST_KEY_SHORT) == 0) break;
    }
    return k;
}

int list_who(int k, ListWho *who) {
    memcpy(who->sid, g_list[k].si.sid, LIST_SID);
    memcpy(who->key, g_list[k].si.key, LIST_KEY_SHORT);
    return sid_set(who->sid) && !bytes_all_zero(who->key, LIST_KEY_SHORT);
}

/* One of a server's addresses asked; open: anyone reaches it there, as its own hosting test found. */
static void row_ask(const PlatAddr *a, const ListRow *row, int open) {
    int k;
    if (!addr_usable(a) || !list_query(a, LQ_LIST)) return;
    k = lq_find(a);
    memcpy(g_lq[k].who.sid, row->sid, LIST_SID);
    memcpy(g_lq[k].who.key, row->key, LIST_KEY_SHORT);
    g_lq[k].named = 1;
    g_lq[k].open = open;
}

/* A server's way in (NET_WAY_*) that lets anyone in. */
int way_open(int way) {
    return way == NET_WAY_OPEN || way == NET_WAY_ROUTER;
}

static void row_texts(int k, const ListRow *row) {
    NetServerInfo *si = &g_list[k].si;
    str_copy(si->name, sizeof(si->name), row->name);
    str_copy(si->track, sizeof(si->track), row->track);
    str_copy(si->rfm, sizeof(si->rfm), row->rfm);
    si->players = row->players;
    si->max_players = row->max_players;
    si->session = row->session;
    si->way = row->way;
    si->way6 = row->way6;
}

/* A server the list server names: shown at once with what it says, its addresses asked; its own answer completes the
   row (IPv6 first when this machine has it). */
void list_server_row(const ListRow *row) {
    ListWho who;
    int k, v6 = internet_v6() && row->query[1].port && addr_usable(&row->query[1]);
    const PlatAddr *at = &row->query[v6 ? 1 : 0];
    char a[64];
    memcpy(who.sid, row->sid, LIST_SID);
    memcpy(who.key, row->key, LIST_KEY_SHORT);
    if (!(row->platforms & 1) || own_server(row->sid, row->key, LIST_KEY_SHORT) || !addr_usable(at)) return;
    k = row_of_who(&who);
    if (k == g_list_n) {
        if (g_list_n >= LIST_MOST || !LIST_ROOM(g_list, g_list_cap, g_list_n + 1)) return;
        memset(&g_list[k], 0, sizeof(g_list[k]));
        g_list_n++;
        g_list[k].si.bits = NET_SI_ACCEPT_PC | (row->flags & LIST_F_PASSWORD ? NET_SI_PASSWORD : 0) |
                            (row->flags & LIST_F_DEDICATED ? NET_SI_DEDICATED : 0) |
                            (row->flags & LIST_F_DOWNLOADS ? NET_SI_AUTODOWNLOADS : 0);
        g_list[k].si.ses_n = 1;
        memcpy(g_list[k].si.sid, row->sid, LIST_SID);
        memcpy(g_list[k].si.key, row->key, LIST_KEY_SHORT);
        memcpy(g_list[k].si.identity, g_identity, 32); /* (the list asked is this version's) */
        g_list[k].version = NET_PROTOCOL;
        g_list[k].qaddr = *at;
        g_list[k].way = way_open(v6 ? row->way6 : row->way) ? LW_DIRECT : LW_RDV;
        g_list[k].source = LQ_LIST;
        g_list[k].kept = g_list[k].pend_t = thread_now_s();
        addr_text(at, a, sizeof(a));
        net_say("net: list: \"%s\" at %s, %s, %s, %d/%d players, named by the list server %.2f s after the list opened; asked %s", row->name, a,
            row->track, row->rfm, row->players, row->max_players, g_list_t0 > 0 ? thread_now_s() - g_list_t0 : 0.0,
            g_list[k].way == LW_RDV ? "through a rendezvous" : "directly");
    }
    if (g_list[k].pend_t > 0) {
        g_list[k].si.game_port = row->game_port;
        g_list[k].addr = row->session_at[at->v6].port ? row->session_at[at->v6] : *at;
        if (!row->session_at[at->v6].port) g_list[k].addr.port = row->game_port;
    }
    g_list[k].gone_t = 0;
    row_texts(k, row);
    if (v6) row_ask(&row->query[1], row, way_open(row->way6));
    row_ask(&row->query[0], row, way_open(row->way));
    row_ask(&row->query_alt, row, 0);
    list_shown(k);
}

/* The players and the session of a listed server moved. */
void list_server_live(const ListWho *who, int players, int session) {
    int k = row_of_who(who);
    if (k == g_list_n) return;
    g_list[k].si.players = (uint8_t)players;
    g_list[k].si.session = (uint8_t)session;
}

void list_row_drop(int k) {
    int i;
    for (i = 0; i < g_lq_n;) {
        if (g_lq[i].named && memcmp(g_lq[i].who.sid, g_list[k].si.sid, LIST_SID) == 0) lq_drop(i);
        else i++;
    }
    g_list[k] = g_list[--g_list_n];
    list_changed();
}

/* The list server says it closed: gone if it never answered; else asked once more directly (a list server may be
   wrong, or be another of two), and gone when it keeps silent (list_gone_watch). */
void list_server_gone(const ListWho *who) {
    int k = row_of_who(who);
    if (k == g_list_n || g_list[k].gone_t > 0) return;
    if (g_list[k].pend_t > 0) list_row_drop(k);
    else g_list[k].gone_t = thread_now_s();
}

/* ---- the queue: each address asked ---- */

#define LIST_TRIES 3       /* an address nobody can introduce this machine to: so many questions, a second apart */
#define OPEN_PATIENCE 1.0  /* a server anyone reaches: asked directly alone so long */
#define INTRO_AFTER 6.0    /* the open servers asked to introduce this machine: the last way */

/* An address of the list was not reached by any way. */
static void lq_failed(int k) {
    char a[64];
    addr_text(&g_lq[k].a, a, sizeof(a));
    if (!g_lq[k].named) {
        net_say("net: list: %s (from %s) did not answer", a, k_lq_name[g_lq[k].source]);
    } else {
        net_say("net: list: %s (from %s) did not answer: not directly, %s%s; %s", a, k_lq_name[g_lq[k].source],
            g_lq[k].meets ? "not by a rendezvous through the list server" : "no rendezvous", g_lq[k].intro ? ", not through the open servers" : "",
            listclient_ports_vary(LC_QUERY) ? "this machine's router gives another port to each address it sends to (a symmetric NAT): no hole "
                                              "punching gets through it; a server whose router opened its ports can still be joined"
                                            : "this machine's router keeps its port: the server's router changes its ports or lets nothing in, "
                                              "or the server is gone");
    }
    lq_drop(k);
}

/* The questions to the list server of one frame, sent together: which servers are to open their way towards this
   machine, per family. */
typedef struct Meetings {
    ListWho who[2][LIST_MEET_MAX];
    int n[2];
} Meetings;

static void meetings_send(Meetings *m, int v6) {
    if (m->n[v6]) listclient_meet(m->who[v6], m->n[v6], v6 ? LC_IPV6 : LC_IPV4);
    m->n[v6] = 0;
}

/* The rendezvous of an address: at once for a server behind a router that lets nobody in, after a second of silence
   for another; again while it does not answer. */
static void lq_meet(ListQuery *q, Meetings *m, double now) {
    static const double at[] = {0.0, 1.5, 4.0, 9.0, 15.0};
    int v6 = q->a.v6 != 0;
    if (!q->named || q->meets >= (int)(sizeof(at) / sizeof(at[0]))) return;
    if (now - q->t0 < at[q->meets] + (q->open ? OPEN_PATIENCE : 0)) return;
    if (m->n[v6] == LIST_MEET_MAX) meetings_send(m, v6);
    m->who[v6][m->n[v6]++] = q->who;
    q->meets++;
    q->way = LW_RDV;
}

/* 1: this address is given up. */
static int lq_over(ListQuery *q, double now) {
    int silent = q->named ? now - q->t0 > INTRO_AFTER : q->tries >= LIST_TRIES && now - q->sent >= 1.0;
    if (silent && !q->intro && q->source != LQ_LAN) {
        q->intro = 1;
        if (intro_ask(g_lsock, 0, &q->a, &q->who)) {
            char a[64];
            addr_text(&q->a, a, sizeof(a));
            net_say("net: list: %s (from %s) did not answer: the open servers known asked to introduce this machine", a, k_lq_name[q->source]);
            q->way = LW_INTRO;
            q->tries = 0;
            return 0;
        }
    }
    return q->named ? now - q->t0 > LIST_PEND_MAX : silent;
}

/* The list server is asked while the page that shows the list is open (net_list_watch at each of its frames): closed
   by the player's Stop, or by his absence. */
#define LIST_ABSENCE 2.0
enum { LIST_SHUT, LIST_OPEN, LIST_AWAY };
static int g_list_state;
static double g_list_watched;

/* The list's punched ways kept open while the player looks at the list (~NAT Keepalive): their query ports asked again
   (their answers refresh the rows); a server said closed asked again quickly. */
static void rows_keep(const uint8_t *question, int n, double now) {
    double every = port_value(PORT_NAT_KEEPALIVE);
    int k;
    if (every < 5.0) every = 5.0;
    for (k = 0; k < g_list_n; k++) {
        ServerList *s = &g_list[k];
        if (s->gone_t > 0) {
            if (now - s->kept < 0.9) continue;
            s->kept = now;
            send_bare(g_lsock, &s->qaddr, NET_QUERY, question, n);
            continue;
        }
        if ((s->way == LW_DIRECT && (!s->alt.port || s->alt_way == LW_DIRECT)) || now - s->kept < every) continue;
        s->kept = now;
        if (s->way != LW_DIRECT) send_bare(g_lsock, &s->qaddr, NET_QUERY, question, n);
        /* (the same server's other family, punched too) */
        if (s->alt.port && s->alt_way != LW_DIRECT) send_bare(g_lsock, &s->alt_q, NET_QUERY, question, n);
    }
}

/* The queue's queries: at most Concurrent Server Updates in flight, each asked again until it answers or is given
   up. */
void list_queue_frame(double now) {
    int k, n, flying = 0, limit = (int)net_option("Concurrent Server Updates", 400);
    NetQuery question = {0, 0};
    Meetings meetings;
    uint8_t pl[NET_PAYLOAD];
    if (!g_lq_n && g_list_state != LIST_OPEN) return;
    for (k = 0; k < g_lq_n; k++) flying += g_lq[k].sent > 0 && now - g_lq[k].sent < 1.0;
    if (!g_list_nonce) plat_random(&g_list_nonce, sizeof(g_list_nonce));
    question.nonce = g_list_nonce;
    n = net_write_query(pl, NET_PAYLOAD, &question);
    list_socket();
    meetings.n[0] = meetings.n[1] = 0;
    for (k = 0; k < g_lq_n;) {
        ListQuery *q = &g_lq[k];
        if (q->t0 > 0 && lq_over(q, now)) {
            lq_failed(k);
            continue;
        }
        if (flying < limit && (q->sent <= 0 || now - q->sent >= (q->named && now - q->t0 < 5.0 ? 0.5 : 1.0))) {
            if (q->t0 <= 0) q->t0 = now;
            if (now - q->sent >= 1.0) flying++;
            send_bare(g_lsock, &q->a, NET_QUERY, pl, n);
            q->sent = now;
            q->tries++;
            g_list_sent = now;
        }
        if (q->t0 > 0) lq_meet(q, &meetings, now);
        k++;
    }
    meetings_send(&meetings, 0);
    meetings_send(&meetings, 1);
    if (g_role == NET_ROLE_NONE && g_list_state == LIST_OPEN) rows_keep(pl, n, now);
}

/* ---- the page ---- */

/* A server met or seen, asked with the others. */
static void ask_known(const PlatAddr *query, int met) {
    list_query(query, met ? LQ_MET : LQ_SEEN);
}

static void favourites_ask(void) {
    int k;
    for (k = 0; k < g_book_n; k++) {
        PlatAddr a;
        if (!resolve_host(g_book[k].ip, &a)) continue;
        /* (their query port: the session's less 100, as the game's defaults) */
        a.port = (unsigned short)(g_book[k].port > 100 ? g_book[k].port - 100 : g_book[k].port);
        list_query(&a, LQ_BOOKMARK);
    }
}

int list_open(void) {
    return g_list_state == LIST_OPEN;
}

/* The permanent servers the signed file names, asked as the others while the Internet list is open. */
void list_permanent_ask(void) {
    const ListFile *f = listfile_now();
    int k;
    for (k = 0; list_open() && k < f->servers; k++) list_query(&f->server[k].at, LQ_FILE);
}

/* The server list refreshed (the JOIN tab, Refresh; spec_multijoueur 3.2): the game starts its Internet update
   (Multiplayer Enum Type 1) or its LAN update (0). The port's Internet update (~Internet List) asks at once the servers
   seen and met, the list server, the LAN and the favourites. */
void net_list_refresh(void) {
    double now = thread_now_s();
    net_lan_search();
    g_list_t0 = now;
    g_list_first = g_unreach_n = g_list_rdv_n = g_list_intro_n = 0;
    favourites_ask();
    listclient_close();
    g_list_state = LIST_SHUT;
    g_list_watched = now;
    if (net_option("Multiplayer Enum Type", 1) < 0.5f || !port_on(PORT_INTERNET_LIST)) return;
    internet_start();
    g_list_state = LIST_OPEN;
    netmet_ask(ask_known);
    list_permanent_ask();
    listclient_open(now);
}

void net_list_watch(void) {
    g_list_watched = thread_now_s();
    if (g_list_state == LIST_AWAY) net_list_refresh();
}

/* Outside a test the list's socket keeps its port from one run to the next (list_port.txt in the port's folder; another
   one when that port is taken): a router that keeps a socket's port outside (most do when they can) then shows this
   machine at the same address again, the one the players met know. */
static int list_port_read(const char *path) {
    uint8_t *d = 0;
    size_t n = 0;
    char t[16] = "";
    int port;
    if (read_file(path, &d, &n) && d && n > 0 && n < sizeof(t)) memcpy(t, d, n);
    free(d);
    port = atoi(t);
    return port < 1025 || port > 65535 ? 0 : port;
}

void list_socket(void) {
    char path[PATH_CAP], t[16];
    int port = 0;
    PlatAddr me;
    if (g_lsock >= 0) return;
    if (g_loop_only && !na_loopback(&g_bind)) na_set_loopback(&g_bind, 0);
    port_dir_path(path, sizeof(path), "list_port.txt");
    if (!g_loop_only) port = list_port_read(path);
    if (port) g_lsock = open_sock(port, !g_loop_only);
    if (g_lsock < 0) g_lsock = open_sock(0, !g_loop_only);
    if (g_lsock < 0 || g_loop_only || plat_udp_local(g_lsock, &me) != 0 || me.port == port) return;
    write_file(path, t, (size_t)snprintf(t, sizeof(t), "%u\n", me.port));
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

/* A server typed by its address, asked as the list's others: it may be behind a router that lets nobody in. */
void net_add_server(const char *address) {
    PlatAddr to;
    char host[96];
    int port = (int)net_option("Query Port Start", 34297), typed;
    if (!plat_net_available() || !address) return;
    identity_make();
    split_host(address, host, sizeof(host), &typed);
    if (!resolve_host(host, &to)) return;
    list_socket();
    if (g_lsock < 0) return;
    to.port = (unsigned short)port;
    net_say("net: MatcherAddServer(): Adding \"%s\" @ port %d", host, port);
    list_query(&to, LQ_TYPED);
}

/* The list's sorts (spec_multijoueur 3.2: GAME NAME, PING, CIRCUIT, PLAYERS, RACE SERIES; Game List Sort Method 0 to
   4): a click on a column sorts the list by it and keeps it in Multiplayer.ini; a click on the column already sorted
   turns its order round, a click on another sorts it in its first order (the game's toggle; which order the
   matchmaker's plugin took first is not in the executable: the port's first is names, circuits and series from A to Z,
   the lowest ping and the most players first). The game sorts the list again when its update is complete; so does the
   port, when its queries are over. */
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

void list_changed(void) {
    g_list_gen++;
}

static void list_sort_now(void) {
    if (g_list_n > 1) qsort(g_list, (size_t)g_list_n, sizeof(g_list[0]), list_cmp);
    list_changed();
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

/* The list's update under way: the status line's "Searching...". */
int net_list_busy(void) {
    ListClientState s;
    if (g_lq_n > 0 || (g_list_t0 > 0 && thread_now_s() - g_list_t0 < 3.0)) return 1;
    if (g_list_state != LIST_OPEN) return 0;
    if (listfile_awaited()) return 1;
    listclient_state(&s);
    return s.places && s.answers >= 0 && !s.whole;
}

/* Stop (REFRESHGAMELISTSTOP): the update ends where it is. */
void net_list_stop(void) {
    g_lq_n = 0;
    g_list_state = LIST_SHUT;
    listclient_close();
    list_sort_now();
}

/* A row the list server named that did not answer within LIST_PEND_MAX: a server whose router lets nobody in, or one
   that has just gone: taken off the list (it comes back when it answers). One said closed that keeps silent: gone. */
static void rows_watch(double now) {
    char a[64];
    int k;
    for (k = g_list_n - 1; k >= 0; k--) {
        const ServerList *s = &g_list[k];
        if (s->pend_t > 0 && now - s->pend_t > LIST_PEND_MAX) {
            addr_text(&s->qaddr, a, sizeof(a));
            net_say("net: list: \"%s\" at %s taken off the list: it did not answer within %.0f s by any way (its router lets nobody in, or "
                "it has just gone)", s->si.name, a, LIST_PEND_MAX);
            g_unreach_n++;
            list_row_drop(k);
        } else if (s->pend_t <= 0 && s->gone_t > 0 && now - s->gone_t > LIST_GONE_WAIT) {
            net_say("net: list: \"%s\" closed", s->si.name);
            list_row_drop(k);
        }
    }
}

/* The servers of another version: those that answered, or those the list server counts (it names none of them). */
static int other_versions(void) {
    ListClientState s;
    char what[64];
    int k, n = 0;
    listclient_state(&s);
    for (k = 0; k < g_list_n; k++) n += net_list_other(k, what, sizeof(what));
    return s.others > n ? s.others : n;
}

void list_frame(double now) {
    static int was;
    int busy;
    if (g_list_watched > 0 && now - g_list_watched > LIST_ABSENCE) {
        /* nobody looks at the list any more: nothing is asked for it */
        if (g_list_state == LIST_OPEN) g_list_state = LIST_AWAY;
        g_list_watched = 0;
        g_lq_n = 0;
        listclient_close();
    }
    list_queue_frame(now);
    rows_watch(now);
    busy = net_list_busy();
    if (was && !busy) {
        list_sort_now();
        net_say("net: list: the update is complete, %d server(s), %d of another version, sorted by method %d", g_list_n, other_versions(),
            (int)net_option("Game List Sort Method", 1));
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

int net_list_ai(int i) {
    char what[64];
    if (i < 0 || i >= g_list_n || g_list[i].pend_t > 0 || net_list_other(i, what, sizeof(what))) return -1;
    return g_list[i].si.ai_physics != 0;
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

/* The list's note (MPLOBBY's last line): what the list server answered, and the servers nobody could reach. */
int net_list_note(char *out, size_t cap) {
    ListClientState s;
    int others, punched = g_list_rdv_n + g_list_intro_n;
    if (g_list_state == LIST_SHUT || !out || !cap) return 0;
    if (listfile_awaited()) return 0; /* (the status line says the search) */
    listclient_state(&s);
    others = other_versions();
    if (!s.places)
        snprintf(out, cap, "%s", port_tr("Internet list: no list server's address is known; the LAN, the favourites and the servers already seen only"));
    else if (s.answers < 0)
        snprintf(out, cap, "%s", lang_tr("Matchmaker Did Not Respond"));
    else if (g_unreach_n)
        snprintf(out, cap, port_tr("%d server(s) could not be reached: a router lets nobody in (see log.txt)"), g_unreach_n);
    else if (others)
        snprintf(out, cap, port_tr("Internet list: %d server(s), and %d of another version of Open-rFactor"), s.servers, others);
    else if (punched)
        snprintf(out, cap, port_tr("Internet list: %d server(s); %d behind a router, reached without any setting"), s.servers, punched);
    else
        snprintf(out, cap, port_tr("Internet list: %d server(s)"), s.servers);
    return 1;
}
