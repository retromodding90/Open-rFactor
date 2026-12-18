/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The game's side of the list server: listclient.h. */
#include "listclient.h"

#include "common.h"
#include "netaddr.h"
#include "third_party/monocypher/monocypher.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* A cookie is good for a minute at least: asked again before that while it is of use. */
#define COOKIE_GOOD 58.0
#define COOKIE_RENEW 45.0
#define PAGE_PERIOD 15.0  /* the list's changes asked */
#define HOLE_WAIT 0.5     /* a page that does not come is lost after so long */
#define UNANSWERED 4      /* questions without an answer: that list server does not respond */
#define LATE_MAX 16
#define TEST_PERIOD 5.2   /* a list server takes one Hosting Test from an address every 5 s */

/* What a list server's port sees of one socket of this machine. */
typedef struct Door {
    uint8_t nonce[LIST_NONCE];
    int tries;             /* questions sent since the last answer */
    double next;           /* the next one */
    uint8_t cookie[LIST_COOKIE];
    double got;            /* when the cookie came, 0 none */
    PlatAddr seen;         /* port 0: not known */
} Door;

/* A server of a list server's list, at its place in that list server's table. */
typedef struct Entry {
    uint32_t change;       /* its last one known, 0: nobody here */
    int round;             /* the last whole list it was in */
    int gone;
    ListWho who;
} Entry;

typedef struct Range {
    uint32_t from, upto;
} Range;

/* The list as one list server told it. */
typedef struct View {
    int on;                /* this address is the one asked (its machine's other family is not) */
    uint32_t known, last;  /* every change up to known is here; the list's last one */
    uint32_t asked_since;
    int answered;          /* a page came since the list opened */
    int pages, tries;
    int round, swept;      /* the whole lists asked one after the other, the last one who was missing is gone of */
    double next;
    Range late[LATE_MAX];  /* pages that came before the ones they follow */
    int late_n;
    int servers, others;
    Entry *entry;          /* by the server's place in the table */
    int entries;
} View;

/* This machine's server as one list server knows it. */
typedef struct Registration {
    int listed;
    uint8_t secret[LIST_SECRET], nonce[LIST_NONCE];
    uint32_t serial;       /* the record last sent, and the last one it answered */
    uint32_t confirmed;
    int tries, told;       /* told: the state of what changes often, last sent */
    uint16_t number;
    double sent, next;
    double here_next[2];   /* the session socket's sign, the query socket's at its other public address */
    int here_n[2];
} Registration;

typedef struct Place {
    PlatAddr at[2];
    uint32_t epoch;        /* its list server's start, 0 not known */
    Door door[LC_SOCKETS][2];
    View view;
    Registration reg;
    double join_next;
    int join_tries, refused;
} Place;

static struct {
    ListClientIo io;
    int on;
    uint8_t identity[32];
    double keepalive, now;
    Place place[LISTCLIENT_PLACES];
    int places;
    int open;              /* the list is shown */
    int serving;
    ListRecord record;
    int lively;            /* counts the changes of its players, its session and its ways */
    uint16_t meeting;      /* the last MEET's number */
    struct {
        int on;
        uint16_t number;   /* its last MEET's */
        ListWho who;
    } join;
    struct {
        int on, tries;
        uint8_t nonce[LIST_NONCE];
        uint16_t port[2][2];
        double next[2];
        ListClientTest got[2];
    } test;
} C;

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vline(C.io.log, 320, fmt, ap);
    va_end(ap);
}

/* What is sent goes through here; message: a writer's size. */
static void send_to(int socket, const Place *p, int port, const uint8_t *data, int size) {
    if (size > 0) C.io.send(socket, &p->at[port], data, size);
}

/* ---- the doors: this machine's sockets seen from the list server's ports ---- */

static int socket_wanted(int socket) {
    if (socket == LC_TEST) return C.test.on;
    if (socket == LC_SESSION) return C.serving || C.join.on;
    return C.open || C.serving || C.join.on;
}

/* The door's cookie can be used. */
static int door_open(const Door *d) {
    return d->got > 0 && C.now - d->got < COOKIE_GOOD;
}

/* How long to wait for an answer after so many questions. */
static double patience(int tries) {
    static const double wait[] = {0.5, 1.0, 1.5};
    if (tries <= 3) return wait[tries > 0 ? tries - 1 : 0];
    return C.serving && !C.open && !C.join.on && !C.test.on ? 15.0 : 5.0;
}

static void door_frame(Place *p, int socket, int port) {
    Door *d = &p->door[socket][port];
    ListHello m;
    uint8_t out[LISTMSG_MTU];
    if (!socket_wanted(socket) || (socket == LC_TEST && port) || !C.io.speaks(socket, p->at[port].v6)) {
        d->tries = 0;
        d->next = 0;
        return;
    }
    if (d->got > 0 && C.now - d->got < COOKIE_RENEW) return;
    if (C.now < d->next) return;
    if (!d->tries) C.io.random(d->nonce, LIST_NONCE);
    memcpy(m.nonce, d->nonce, LIST_NONCE);
    d->tries++;
    d->next = C.now + patience(d->tries);
    send_to(socket, p, port, out, listmsg_write_hello(out, sizeof(out), &m));
}

/* The question goes again at once: its cookie was refused. */
static void door_again(Door *d) {
    d->got = 0;
    d->tries = 0;
    d->next = 0;
}

/* The line of this door goes out by another public address than that of the list server's first port: a line of two. */
static int second_address(const Place *p, int socket) {
    const Door *d = p->door[socket];
    return !p->at[0].v6 && door_open(&d[1]) && d[0].seen.port && !na_host_eq(&d[0].seen, &d[1].seen);
}

/* ---- the list ---- */

static int same_server(const ListWho *a, const ListWho *b) {
    return memcmp(a->sid, b->sid, LIST_SID) == 0 && memcmp(a->key, b->key, LIST_KEY_SHORT) == 0;
}

/* The list to be asked whole: nothing of it is known. */
static void view_again(View *v) {
    Entry *entry = v->entry;
    int entries = v->entries;
    if (entry) memset(entry, 0, (size_t)entries * sizeof(*entry));
    memset(v, 0, sizeof(*v));
    v->entry = entry;
    v->entries = entries;
}

static void entry_gone(Entry *e) {
    if (!e->change || e->gone) return;
    e->gone = 1;
    C.io.gone(&e->who);
}

static void row_in(View *v, const ListRow *row) {
    ListWho who;
    Entry *e;
    if (!LIST_ROOM(v->entry, v->entries, row->id + 1)) return;
    e = &v->entry[row->id];
    if (row->change < e->change) return;
    e->round = v->round;
    if (row->change == e->change) return;
    if (row->kind == LIST_ROW_GONE) {
        entry_gone(e);
        e->gone = 1;
    } else if (row->kind == LIST_ROW_LIVE) {
        if (e->change && !e->gone) C.io.live(&e->who, row->players, row->session);
    } else {
        memcpy(who.sid, row->sid, LIST_SID);
        memcpy(who.key, row->key, LIST_KEY_SHORT);
        if (!same_server(&who, &e->who)) entry_gone(e);
        e->who = who;
        e->gone = 0;
        C.io.row(row);
    }
    e->change = row->change;
}

/* A page's range joined to what is known; one that does not follow it waits for what is missing. */
static void range_in(View *v, uint32_t from, uint32_t upto) {
    int i, joined = 1;
    if (from > v->known) {
        if (v->late_n < LATE_MAX) v->late[v->late_n++] = (Range){from, upto};
        return;
    }
    if (upto > v->known) v->known = upto;
    while (joined) {
        for (i = 0, joined = 0; i < v->late_n; i++) {
            if (v->late[i].from > v->known) continue;
            if (v->late[i].upto > v->known) v->known = v->late[i].upto;
            v->late[i--] = v->late[--v->late_n];
            joined = 1;
        }
    }
}

static int view_whole(const View *v) {
    return v->answered && v->known >= v->last && !v->late_n;
}

/* The whole list came again (the list server could not tell the changes alone any more): who was not in it is gone. */
static void drop_forgotten(View *v) {
    int i;
    for (i = 0; i < v->entries; i++) {
        if (v->entry[i].round != v->round) entry_gone(&v->entry[i]);
    }
}

static void ask_list(Place *p) {
    View *v = &p->view;
    ListAsk m = {.epoch = p->epoch, .since = v->known};
    uint8_t out[LISTMSG_MTU];
    int i;
    for (i = 0; i < v->late_n; i++) {
        if (!m.until || v->late[i].from < m.until) m.until = v->late[i].from;
    }
    memcpy(m.cookie, p->door[LC_QUERY][0].cookie, LIST_COOKIE);
    memcpy(m.identity, C.identity, sizeof(m.identity));
    v->asked_since = m.since;
    v->pages = 0;
    v->tries++;
    v->next = C.now + patience(v->tries);
    send_to(LC_QUERY, p, 0, out, listmsg_write_ask(out, sizeof(out), &m));
}

static void page_in(Place *p, const uint8_t *data, int size) {
    View *v = &p->view;
    ListPage page;
    ListRow row;
    int at = 0;
    if (!v->on || !listmsg_read_page(data, size, &page) || page.epoch != p->epoch) return;
    if (!page.from && v->asked_since) {
        v->known = v->asked_since = 0;
        v->late_n = 0;
        v->round++;
    }
    while (listmsg_next_row(data, size, &at, &row)) row_in(v, &row);
    range_in(v, page.from, page.upto);
    v->answered = 1;
    v->last = page.last;
    v->servers = page.servers;
    v->others = page.others;
    v->tries = 0;
    p->refused = 0;
    v->next = C.now + (view_whole(v) ? PAGE_PERIOD : HOLE_WAIT);
    if (view_whole(v)) {
        if (v->swept != v->round) drop_forgotten(v);
        v->swept = v->round;
    } else if (++v->pages == LIST_PAGES_MAX && !v->late_n) {
        ask_list(p); /* the rest of a long list, at once */
    }
}

/* Another of this list server's addresses is asked the list already. */
static int twin_asked(const Place *p) {
    int i;
    for (i = 0; i < C.places; i++) {
        const Place *q = &C.place[i];
        if (q != p && q->epoch == p->epoch && q->view.on) return 1;
    }
    return 0;
}

static void view_frame(Place *p) {
    View *v = &p->view;
    if (!C.open || !door_open(&p->door[LC_QUERY][0])) return;
    if (v->on && v->tries >= UNANSWERED) v->on = 0; /* its other address may answer */
    if (!v->on) {
        if (twin_asked(p)) return;
        if (C.now < v->next && v->tries >= UNANSWERED) return;
        view_again(v);
        v->on = 1;
    }
    if (C.now >= v->next) ask_list(p);
}

/* ---- this machine's server ---- */

static void announce(Place *p) {
    Registration *r = &p->reg;
    ListAnnounce m = {.rec = C.record, .seen = p->door[LC_QUERY][0].seen};
    uint8_t out[LISTMSG_MTU];
    if (!r->tries) C.io.random(r->nonce, LIST_NONCE);
    memcpy(m.cookie, p->door[LC_QUERY][0].cookie, LIST_COOKIE);
    memcpy(m.nonce, r->nonce, LIST_NONCE);
    C.io.sign(&m);
    r->serial = C.record.serial;
    r->told = C.lively;
    r->sent = C.now;
    r->next = C.now + (r->tries < 4 ? (double)(1 << r->tries) : 15.0);
    r->tries++;
    send_to(LC_QUERY, p, 0, out, listmsg_write_announce(out, sizeof(out), &m));
}

static void sign_of_life(Place *p) {
    Registration *r = &p->reg;
    const ListRecord *rec = &C.record;
    ListAlive m = {.number = ++r->number, .players = rec->players, .session = rec->session, .way = rec->way,
                   .way6 = rec->way6, .game_port = rec->game_port, .query_port = rec->query_port};
    uint8_t out[LISTMSG_MTU];
    memcpy(m.sid, rec->sid, LIST_SID);
    memcpy(m.secret, r->secret, LIST_SECRET);
    r->told = C.lively;
    r->sent = C.now;
    r->next = C.now + (r->tries < 4 ? (double)(1 << r->tries) : C.keepalive);
    r->tries++;
    send_to(LC_QUERY, p, 0, out, listmsg_write_alive(out, sizeof(out), &m));
}

/* Another of the server's addresses shown to the list server, again at the signs of life's pace: what it keeps open in
   this machine's router is the way a rendezvous comes in by. */
static void here(Place *p, int which) {
    static const double soon[] = {1.0, 2.0, 4.0};
    Registration *r = &p->reg;
    int socket = which == LIST_HERE_SESSION ? LC_SESSION : LC_QUERY, port = which == LIST_HERE_SESSION ? 0 : 1;
    ListHere m = {.which = (uint8_t)which};
    uint8_t out[LISTMSG_MTU];
    if (C.now < r->here_next[which]) return;
    if (!door_open(&p->door[socket][port]) || (which == LIST_HERE_QUERY && !second_address(p, LC_QUERY))) return;
    memcpy(m.cookie, p->door[socket][port].cookie, LIST_COOKIE);
    memcpy(m.sid, C.record.sid, LIST_SID);
    memcpy(m.secret, r->secret, LIST_SECRET);
    r->here_next[which] = C.now + (r->here_n[which] < 3 ? soon[r->here_n[which]] : C.keepalive);
    r->here_n[which]++;
    send_to(socket, p, port, out, listmsg_write_here(out, sizeof(out), &m));
}

static void registration_frame(Place *p) {
    Registration *r = &p->reg;
    if (!C.serving) return;
    if (!r->listed || r->confirmed != C.record.serial) {
        int fresh = r->serial != C.record.serial && C.now - r->sent >= 1.0;
        if (!door_open(&p->door[LC_QUERY][0])) return;
        if (fresh) r->tries = 0;
        if (fresh || C.now >= r->next) announce(p);
    } else if (C.now >= r->next || (r->told != C.lively && C.now - r->sent >= 1.0)) {
        sign_of_life(p);
    }
    if (!r->listed) return;
    here(p, LIST_HERE_SESSION);
    here(p, LIST_HERE_QUERY);
}

static void listed_in(Place *p, const uint8_t *data, int size) {
    Registration *r = &p->reg;
    ListListed m;
    char a[64];
    int k;
    if (!C.serving || !listmsg_read_listed(data, size, &m) || memcmp(m.sid, C.record.sid, LIST_SID) != 0 ||
        memcmp(m.nonce, r->nonce, LIST_NONCE) != 0) {
        return;
    }
    r->confirmed = r->serial;
    memcpy(r->secret, m.secret, LIST_SECRET);
    for (k = 0; k < m.intro_n; k++) C.io.introducer(&m.intro[k]);
    r->tries = 0;
    r->next = C.now + C.keepalive;
    p->refused = 0;
    if (r->listed) return;
    r->listed = 1;
    memset(r->here_next, 0, sizeof(r->here_next));
    memset(r->here_n, 0, sizeof(r->here_n));
    na_text(&p->door[LC_QUERY][0].seen, a, sizeof(a));
    say("net: list server: this server is listed, its query port seen as %s; %d open server(s) given as introducers", a,
        m.intro_n);
}

static void peer_in(const Place *p, const uint8_t *data, int size) {
    ListPeer m;
    if (!C.serving || !p->reg.listed || !listmsg_read_peer(data, size, &m)) return;
    if (memcmp(m.sid, C.record.sid, LIST_SID) != 0 || crypto_verify16(m.secret, p->reg.secret) != 0) return;
    C.io.peer(m.which ? LC_SESSION : LC_QUERY, &m.player);
}

static void check_in(const Place *p, const uint8_t *data, int size) {
    ListCheck m;
    uint8_t out[LISTMSG_MTU];
    if (!C.serving || !listmsg_read_check(data, size, &m) || memcmp(m.sid, C.record.sid, LIST_SID) != 0) return;
    send_to(LC_QUERY, p, 0, out, listmsg_write_checked(out, sizeof(out), &m));
}

/* ---- the rendezvous ---- */

static void meet(Place *p, int socket, const ListWho *who, int n) {
    int k, port, ports = second_address(p, socket) ? 2 : 1;
    for (port = 0; port < ports; port++) {
        const Door *d = &p->door[socket][port];
        uint16_t *number = socket == LC_SESSION ? &C.join.number : &C.meeting;
        if (!door_open(d)) continue;
        for (k = 0; k < n; k += LIST_MEET_MAX) {
            ListMeet m = {.number = ++*number, .which = socket == LC_SESSION};
            uint8_t out[LISTMSG_MTU];
            m.n = (uint8_t)(n - k < LIST_MEET_MAX ? n - k : LIST_MEET_MAX);
            memcpy(m.who, who + k, m.n * sizeof(*who));
            memcpy(m.cookie, d->cookie, LIST_COOKIE);
            send_to(socket, p, port, out, listmsg_write_meet(out, sizeof(out), &m));
        }
    }
}

void listclient_meet(const ListWho *who, int n, int families) {
    int i;
    for (i = 0; i < C.places; i++) {
        Place *p = &C.place[i];
        if (families & (p->at[0].v6 ? LC_IPV6 : LC_IPV4)) meet(p, LC_QUERY, who, n);
    }
}

static void join_frame(Place *p) {
    static const double wait[] = {1.0, 1.5, 2.5};
    if (!C.join.on || C.now < p->join_next || !door_open(&p->door[LC_SESSION][0])) return;
    p->join_next = C.now + (p->join_tries < 3 ? wait[p->join_tries] : 5.0);
    p->join_tries++;
    meet(p, LC_SESSION, &C.join.who, 1);
}

static void met_in(const uint8_t *data, int size) {
    ListMet m;
    if (!C.join.on || !listmsg_read_met(data, size, &m) || !m.which) return;
    /* (one server is asked at a time: an answer is to one of its last questions) */
    if ((uint16_t)(C.join.number - m.number) > 8 || m.n != 1 || m.state[0] != LIST_MET_TOLD) return;
    C.io.met(&m.session);
}

void listclient_join(const ListWho *who, double now) {
    int i;
    C.now = now;
    C.join.on = who != 0;
    if (!who) return;
    C.join.who = *who;
    C.io.random(&C.join.number, sizeof(C.join.number));
    for (i = 0; i < C.places; i++) {
        C.place[i].join_next = 0;
        C.place[i].join_tries = 0;
    }
}

/* ---- the Hosting Test ---- */

void listclient_test(const uint16_t port4[2], const uint16_t port6[2]) {
    memset(&C.test, 0, sizeof(C.test));
    C.test.on = C.on;
    memcpy(C.test.port[0], port4, sizeof(C.test.port[0]));
    memcpy(C.test.port[1], port6, sizeof(C.test.port[1]));
    if (C.on) C.io.random(C.test.nonce, LIST_NONCE);
}

void listclient_test_over(void) {
    C.test.on = 0;
}

void listclient_test_state(int v6, ListClientTest *test) {
    *test = C.test.got[v6 != 0];
}

static void test_frame(const Place *p) {
    int v6 = p->at[0].v6 != 0;
    ListTest m;
    uint8_t out[LISTMSG_MTU];
    if (!C.test.on || C.test.got[v6].asked || C.now < C.test.next[v6] || !door_open(&p->door[LC_TEST][0])) return;
    if (C.test.port[v6][0] < 1025 || C.test.port[v6][1] < 1025) return;
    C.test.next[v6] = C.now + 1.5;
    memcpy(m.cookie, p->door[LC_TEST][0].cookie, LIST_COOKIE);
    memcpy(m.nonce, C.test.nonce, LIST_NONCE);
    memcpy(m.port, C.test.port[v6], sizeof(m.port));
    send_to(LC_TEST, p, 0, out, listmsg_write_test(out, sizeof(out), &m));
}

/* A probe comes from a port of the list server that never spoke to this machine: known by the test's number. */
static void probe_in(int socket, const PlatAddr *from, const uint8_t *data, int size) {
    ListClientTest *got = &C.test.got[from->v6 != 0];
    ListProbe m;
    if (!C.test.on || !listmsg_read_probe(data, size, &m) || memcmp(m.nonce, C.test.nonce, LIST_NONCE) != 0) return;
    if (socket == LC_TEST && m.which == LIST_PROBE_ASKER) got->asked = 1;
    if (socket == LC_SESSION) got->got[0] = 1;
    if (socket == LC_QUERY) got->got[1] = 1;
}

/* ---- in ---- */

/* The list server started again: it knows nobody any more, and its numbers are others. */
static void place_started_again(Place *p, uint32_t epoch) {
    if (p->epoch) say("net: list server: it started again: this machine makes itself known anew");
    p->epoch = epoch;
    view_again(&p->view);
    p->reg.listed = 0;
    p->reg.tries = 0;
    p->reg.next = 0;
}

static void welcome_in(Place *p, int socket, int port, const uint8_t *data, int size) {
    Door *d = &p->door[socket][port];
    ListWelcome m;
    if (!listmsg_read_welcome(data, size, &m) || !d->tries || memcmp(m.nonce, d->nonce, LIST_NONCE) != 0) return;
    if (m.epoch != p->epoch) place_started_again(p, m.epoch);
    memcpy(d->cookie, m.cookie, LIST_COOKIE);
    d->seen = m.seen;
    d->got = C.now;
    d->tries = 0;
    d->next = 0;
}

static void refused_in(Place *p, int socket, int port, const uint8_t *data, int size) {
    static const char *const k_why[LIST_REASONS + 1] = {
        "", "", "", "too many questions or servers from this address", "it is full",
        "blocked by its keeper", "the record or its address does not hold", "it speaks another version"};
    Registration *r = &p->reg;
    ListRefused m;
    if (!listmsg_read_refused(data, size, &m)) return;
    if (m.reason == LIST_NO_COOKIE) {
        door_again(&p->door[socket][port]);
        if (!r->listed) r->next = 0;
        p->view.next = 0;
        p->join_next = 0;
        return;
    }
    if (m.reason == LIST_UNKNOWN) {
        if (!C.serving || memcmp(m.what, C.record.sid, LIST_SID) != 0 || !r->listed) return;
        r->listed = 0;
        r->tries = 0;
        r->next = 0;
        return;
    }
    if (m.reason != p->refused) say("net: list server: refused: %s", k_why[m.reason]);
    p->refused = m.reason;
    if (m.reason == LIST_BAD_RECORD) door_again(&p->door[LC_QUERY][0]); /* its address may have changed */
    if (!r->listed) r->next = C.now + 15.0;
    if (p->view.next < C.now + 2.0) p->view.next = C.now + 2.0;
    if (memcmp(m.what, C.test.nonce, LIST_NONCE) == 0) C.test.next[p->at[0].v6 != 0] = C.now + TEST_PERIOD;
}

static Place *place_at(const PlatAddr *from, int *port) {
    int i;
    for (i = 0; i < C.places; i++) {
        for (*port = 0; *port < 2; ++*port) {
            if (na_eq(&C.place[i].at[*port], from)) return &C.place[i];
        }
    }
    return 0;
}

int listclient_input(int socket, const PlatAddr *from, const uint8_t *data, int size, double now) {
    int kind = listmsg_kind(data, size), port;
    Place *p;
    if (!kind) return 0;
    if (!C.on || kind < 0) return 1;
    C.now = now;
    if (kind == LISTMSG_PROBE) {
        probe_in(socket, from, data, size);
        return 1;
    }
    p = place_at(from, &port);
    if (!p) return 1;
    switch (kind) {
    case LISTMSG_WELCOME: welcome_in(p, socket, port, data, size); break;
    case LISTMSG_REFUSED: refused_in(p, socket, port, data, size); break;
    case LISTMSG_MET: met_in(data, size); break;
    default: break;
    }
    if (socket != LC_QUERY) return 1;
    switch (kind) {
    case LISTMSG_CHECK: check_in(p, data, size); break;
    case LISTMSG_LISTED: listed_in(p, data, size); break;
    case LISTMSG_ALIVE_OK: {
        ListAliveOk m;
        if (listmsg_read_alive_ok(data, size, &m) && m.number == p->reg.number && p->reg.listed) {
            p->reg.tries = 0;
            p->reg.next = p->reg.sent + C.keepalive;
        }
        break;
    }
    case LISTMSG_PEER: peer_in(p, data, size); break;
    case LISTMSG_PAGE: page_in(p, data, size); break;
    default: break;
    }
    return 1;
}

/* ---- the caller's side ---- */

void listclient_start(const ListClientIo *io, const uint8_t identity[32], double keepalive) {
    C.io = *io;
    memcpy(C.identity, identity, sizeof(C.identity));
    C.keepalive = keepalive < 5.0 ? 5.0 : keepalive;
    C.on = 1;
}

int listclient_started(void) {
    return C.on;
}

static void place_free(Place *p) {
    free(p->view.entry);
    memset(p, 0, sizeof(*p));
}

void listclient_places(const ListPlace *place, int n) {
    int i;
    if (n > LISTCLIENT_PLACES) n = LISTCLIENT_PLACES;
    for (i = 0; i < n || i < C.places; i++) {
        Place *p = &C.place[i];
        if (i < n && i < C.places && na_eq(&p->at[0], &place[i].at[0]) && na_eq(&p->at[1], &place[i].at[1])) continue;
        place_free(p);
        if (i < n) memcpy(p->at, place[i].at, sizeof(p->at));
    }
    C.places = n;
}

void listclient_moved(int socket) {
    int i;
    for (i = 0; i < C.places; i++) {
        Place *p = &C.place[i];
        memset(p->door[socket], 0, sizeof(p->door[socket]));
        if (socket == LC_QUERY) {
            view_again(&p->view);
            memset(&p->reg, 0, sizeof(p->reg));
        }
    }
}

void listclient_open(double now) {
    int i;
    C.now = now;
    C.open = C.on;
    for (i = 0; i < C.places; i++) {
        view_again(&C.place[i].view);
        C.place[i].refused = 0;
    }
}

void listclient_close(void) {
    int i;
    C.open = 0;
    for (i = 0; i < C.places; i++) C.place[i].view.on = 0;
}

void listclient_state(ListClientState *state) {
    int i, silent = 0, whole = 0, asked = 0;
    memset(state, 0, sizeof(*state));
    state->places = C.places;
    for (i = 0; i < C.places; i++) {
        const Place *p = &C.place[i];
        const Door *d = &p->door[LC_QUERY][0];
        int unheard = !door_open(d) && d->tries >= UNANSWERED;
        if (p->refused) state->refused = p->refused;
        if (unheard || !C.io.speaks(LC_QUERY, p->at[0].v6)) silent++;
        else if (p->view.answered || p->reg.listed) state->answers = 1;
        if (!p->view.on) continue;
        asked++;
        whole += view_whole(&p->view);
        if (p->view.servers > state->servers) state->servers = p->view.servers;
        if (p->view.others > state->others) state->others = p->view.others;
    }
    state->whole = asked && whole == asked;
    if (C.places && silent == C.places) state->answers = -1;
}

/* What an announce says and a sign of life does not. */
static int record_differs(const ListRecord *a, const ListRecord *b) {
    return memcmp(a->sid, b->sid, sizeof(a->sid)) != 0 || memcmp(a->key, b->key, sizeof(a->key)) != 0 ||
           memcmp(a->identity, b->identity, sizeof(a->identity)) != 0 || a->flags != b->flags ||
           a->platforms != b->platforms || a->max_players != b->max_players || strcmp(a->name, b->name) != 0 ||
           strcmp(a->track, b->track) != 0 || strcmp(a->rfm, b->rfm) != 0;
}

static int life_differs(const ListRecord *a, const ListRecord *b) {
    return a->players != b->players || a->session != b->session || a->way != b->way || a->way6 != b->way6 ||
           a->game_port != b->game_port || a->query_port != b->query_port;
}

static void server_closed(void) {
    ListClosed m;
    uint8_t out[LISTMSG_MTU];
    int i;
    memcpy(m.sid, C.record.sid, LIST_SID);
    for (i = 0; i < C.places; i++) {
        Place *p = &C.place[i];
        if (p->reg.listed) {
            /* (twice: nothing is heard of it, and the socket closes now) */
            memcpy(m.secret, p->reg.secret, LIST_SECRET);
            send_to(LC_QUERY, p, 0, out, listmsg_write_closed(out, sizeof(out), &m));
            send_to(LC_QUERY, p, 0, out, listmsg_write_closed(out, sizeof(out), &m));
        }
        memset(&p->reg, 0, sizeof(p->reg));
    }
}

void listclient_announce(const ListRecord *record, double now) {
    uint32_t serial = C.record.serial;
    C.now = now;
    if (!record || !C.on) {
        if (C.serving) server_closed();
        C.serving = 0;
        memset(&C.record, 0, sizeof(C.record));
        return;
    }
    if (C.serving && life_differs(record, &C.record)) C.lively++;
    if (!C.serving || record_differs(record, &C.record)) serial++;
    C.record = *record;
    C.record.serial = serial;
    C.serving = 1;
}

int listclient_seen(int socket, int v6, PlatAddr *out, int max) {
    int i, port, k, n = 0;
    for (i = 0; i < C.places; i++) {
        for (port = 0; port < 2; port++) {
            const PlatAddr *a = &C.place[i].door[socket][port].seen;
            if (!a->port || (a->v6 != 0) != (v6 != 0)) continue;
            for (k = 0; k < n && !na_eq(&out[k], a); k++) {}
            if (k == n && n < max) out[n++] = *a;
        }
    }
    return n;
}

int listclient_ports_vary(int socket) {
    PlatAddr seen[2 * LISTCLIENT_PLACES];
    int n = listclient_seen(socket, 0, seen, 2 * LISTCLIENT_PLACES), i, k;
    for (i = 0; i < n; i++) {
        for (k = i + 1; k < n; k++) {
            if (na_host_eq(&seen[i], &seen[k])) return 1; /* one public address, two ports */
        }
    }
    return 0;
}

void listclient_frame(double now) {
    int i, socket, port;
    C.now = now;
    if (!C.on) return;
    for (i = 0; i < C.places; i++) {
        Place *p = &C.place[i];
        for (socket = 0; socket < LC_SOCKETS; socket++) {
            for (port = 0; port < 2; port++) door_frame(p, socket, port);
        }
        view_frame(p);
        registration_frame(p);
        join_frame(p);
        test_frame(p);
    }
}
