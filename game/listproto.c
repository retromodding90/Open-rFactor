/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The messages between the game and the list server (listproto.h), read and written with the same cursors as the
   game's protocol (netbytes.h). */
#include "listproto.h"

#include "byteorder.h"
#include "netaddr.h"
#include "netbytes.h"
#include "third_party/monocypher/monocypher-ed25519.h"

#include <string.h>

static const uint8_t k_magic[4] = {'O', 'R', 'F', 'L'};

static void put_header(Wr *w, int kind) {
    wr_bytes(w, k_magic, 4);
    wr_u8(w, LISTMSG_VERSION);
    wr_u8(w, (unsigned)kind);
}

static void take_header(Rd *r, int kind) {
    uint8_t magic[4];
    rd_bytes(r, magic, 4);
    if (memcmp(magic, k_magic, 4) != 0 || rd_u8(r) != LISTMSG_VERSION || rd_u8(r) != (unsigned)kind) r->bad = 1;
}

int listmsg_kind(const uint8_t *data, int size) {
    if (!data || size < LISTMSG_HEADER || size > LISTMSG_MTU || memcmp(data, k_magic, 4) != 0) return 0;
    if (data[4] != LISTMSG_VERSION) return -1;
    return data[5] >= 1 && data[5] <= LISTMSG_KINDS ? data[5] : 0;
}

/* ---- the fields several messages share ---- */

static void put_host(Wr *w, const PlatAddr *a) {
    wr_bytes(w, a->ip, na_len(a));
}

static void take_host(Rd *r, int v6, PlatAddr *a) {
    memset(a, 0, sizeof(*a));
    a->v6 = (unsigned char)v6;
    rd_bytes(r, a->ip, v6 ? 16 : 4);
}

/* An address: its family (4, 6, or 0 none), its bytes, its port. */
static void put_addr(Wr *w, const PlatAddr *a) {
    wr_u8(w, !a->port ? 0 : a->v6 ? 6 : 4);
    if (!a->port) return;
    put_host(w, a);
    wr_u16(w, a->port);
}

static void take_addr(Rd *r, int may_be_none, PlatAddr *a) {
    unsigned family = rd_u8(r);
    memset(a, 0, sizeof(*a));
    if (family != 4 && family != 6) {
        if (family || !may_be_none) r->bad = 1;
        return;
    }
    take_host(r, family == 6, a);
    a->port = (unsigned short)rd_range(r, rd_u16(r), 1, 65535);
}

static void take_sid(Rd *r, uint8_t sid[LIST_SID]) {
    rd_bytes(r, sid, LIST_SID);
    if (bytes_all_zero(sid, LIST_SID)) r->bad = 1;
}

/* The two ways a server is reached, on one byte. */
static void put_ways(Wr *w, unsigned way, unsigned way6) {
    wr_u8(w, way | way6 << 4);
}

static void take_ways(Rd *r, uint8_t *way, uint8_t *way6) {
    unsigned both = rd_u8(r);
    *way = (uint8_t)rd_range(r, both & 15, 0, 3);
    *way6 = (uint8_t)rd_range(r, both >> 4, 0, 3);
}

static void put_record(Wr *w, const ListRecord *m) {
    wr_bytes(w, m->sid, LIST_SID);
    wr_bytes(w, m->key, LIST_KEY);
    wr_bytes(w, m->identity, 32);
    wr_u32(w, m->serial);
    wr_u8(w, m->flags);
    wr_u8(w, m->platforms);
    wr_u8(w, m->players);
    wr_u8(w, m->max_players);
    wr_u8(w, m->session);
    put_ways(w, m->way, m->way6);
    wr_u16(w, m->game_port);
    wr_u16(w, m->query_port);
    wr_text(w, m->name, LIST_NAME_MAX);
    wr_text(w, m->track, LIST_TRACK_MAX);
    wr_text(w, m->rfm, LIST_RFM_MAX);
}

static void take_record(Rd *r, ListRecord *m) {
    take_sid(r, m->sid);
    rd_bytes(r, m->key, LIST_KEY);
    rd_bytes(r, m->identity, 32);
    m->serial = rd_u32(r);
    m->flags = (uint8_t)rd_range(r, rd_u8(r), 0, LIST_F_ALL);
    m->platforms = (uint8_t)rd_range(r, rd_u8(r), 1, 7);
    m->players = (uint8_t)rd_range(r, rd_u8(r), 0, 104);
    m->max_players = (uint8_t)rd_range(r, rd_u8(r), 1, 104);
    m->session = (uint8_t)rd_range(r, rd_u8(r), 0, 15);
    take_ways(r, &m->way, &m->way6);
    m->game_port = (uint16_t)rd_range(r, rd_u16(r), 1025, 65535);
    m->query_port = (uint16_t)rd_u16(r);
    rd_text(r, m->name, LIST_NAME_MAX);
    rd_text(r, m->track, LIST_TRACK_MAX);
    rd_text(r, m->rfm, LIST_RFM_MAX);
    if (!m->name[0]) r->bad = 1;
}

/* ---- the messages ---- */

#define WRITER(name, kind, Type) \
    int listmsg_write_##name(uint8_t *data, int room, const Type *m) { \
        Wr w = {data, room < LISTMSG_MTU ? room : LISTMSG_MTU, 0, 0}; \
        put_header(&w, kind);
#define WRITER_END \
        return wr_end(&w); \
    }
#define READER(name, kind, Type) \
    int listmsg_read_##name(const uint8_t *data, int size, Type *m) { \
        Rd r = {data, size, 0, 0}; \
        memset(m, 0, sizeof(*m)); \
        if (!data || size > LISTMSG_MTU) return 0; \
        take_header(&r, kind);
#define READER_END \
        return rd_end(&r); \
    }

WRITER(hello, LISTMSG_HELLO, ListHello)
    static const uint8_t padding[LIST_HELLO_SIZE];
    wr_bytes(&w, m->nonce, LIST_NONCE);
    wr_bytes(&w, padding, LIST_HELLO_SIZE - LISTMSG_HEADER - LIST_NONCE);
WRITER_END
READER(hello, LISTMSG_HELLO, ListHello)
    uint8_t padding[LIST_HELLO_SIZE - LISTMSG_HEADER - LIST_NONCE];
    rd_bytes(&r, m->nonce, LIST_NONCE);
    rd_bytes(&r, padding, (int)sizeof(padding));
    if (!bytes_all_zero(padding, sizeof(padding))) r.bad = 1;
READER_END

WRITER(welcome, LISTMSG_WELCOME, ListWelcome)
    wr_bytes(&w, m->nonce, LIST_NONCE);
    wr_bytes(&w, m->cookie, LIST_COOKIE);
    put_addr(&w, &m->seen);
    wr_u32(&w, m->epoch);
WRITER_END
READER(welcome, LISTMSG_WELCOME, ListWelcome)
    rd_bytes(&r, m->nonce, LIST_NONCE);
    rd_bytes(&r, m->cookie, LIST_COOKIE);
    take_addr(&r, 0, &m->seen);
    m->epoch = rd_u32(&r);
READER_END

WRITER(test, LISTMSG_TEST, ListTest)
    wr_bytes(&w, m->cookie, LIST_COOKIE);
    wr_bytes(&w, m->nonce, LIST_NONCE);
    wr_u16(&w, m->port[0]);
    wr_u16(&w, m->port[1]);
WRITER_END
READER(test, LISTMSG_TEST, ListTest)
    rd_bytes(&r, m->cookie, LIST_COOKIE);
    rd_bytes(&r, m->nonce, LIST_NONCE);
    m->port[0] = (uint16_t)rd_range(&r, rd_u16(&r), 1025, 65535);
    m->port[1] = (uint16_t)rd_range(&r, rd_u16(&r), 1025, 65535);
READER_END

WRITER(probe, LISTMSG_PROBE, ListProbe)
    wr_bytes(&w, m->nonce, LIST_NONCE);
    wr_u8(&w, m->which);
WRITER_END
READER(probe, LISTMSG_PROBE, ListProbe)
    rd_bytes(&r, m->nonce, LIST_NONCE);
    m->which = (uint8_t)rd_range(&r, rd_u8(&r), LIST_PROBE_SESSION, LIST_PROBE_ASKER);
READER_END

WRITER(announce, LISTMSG_ANNOUNCE, ListAnnounce)
    wr_bytes(&w, m->cookie, LIST_COOKIE);
    put_record(&w, &m->rec);
    put_addr(&w, &m->seen);
    wr_bytes(&w, m->sig, LIST_SIG);
    wr_bytes(&w, m->nonce, LIST_NONCE);
WRITER_END
READER(announce, LISTMSG_ANNOUNCE, ListAnnounce)
    rd_bytes(&r, m->cookie, LIST_COOKIE);
    take_record(&r, &m->rec);
    take_addr(&r, 0, &m->seen);
    rd_bytes(&r, m->sig, LIST_SIG);
    rd_bytes(&r, m->nonce, LIST_NONCE);
READER_END

#define CHECK_MESSAGE(name, kind) \
WRITER(name, kind, ListCheck) \
    wr_bytes(&w, m->sid, LIST_SID); \
    wr_bytes(&w, m->number, LIST_NONCE); \
WRITER_END \
READER(name, kind, ListCheck) \
    take_sid(&r, m->sid); \
    rd_bytes(&r, m->number, LIST_NONCE); \
READER_END
CHECK_MESSAGE(check, LISTMSG_CHECK)
CHECK_MESSAGE(checked, LISTMSG_CHECKED)

WRITER(listed, LISTMSG_LISTED, ListListed)
    int k;
    wr_bytes(&w, m->sid, LIST_SID);
    wr_bytes(&w, m->nonce, LIST_NONCE);
    wr_bytes(&w, m->secret, LIST_SECRET);
    wr_u8(&w, m->intro_n);
    for (k = 0; k < m->intro_n && k < LIST_INTRODUCERS; k++) put_addr(&w, &m->intro[k]);
WRITER_END
READER(listed, LISTMSG_LISTED, ListListed)
    int k;
    take_sid(&r, m->sid);
    rd_bytes(&r, m->nonce, LIST_NONCE);
    rd_bytes(&r, m->secret, LIST_SECRET);
    m->intro_n = (uint8_t)rd_range(&r, rd_u8(&r), 0, LIST_INTRODUCERS);
    for (k = 0; !r.bad && k < m->intro_n; k++) take_addr(&r, 0, &m->intro[k]);
READER_END

WRITER(alive, LISTMSG_ALIVE, ListAlive)
    wr_bytes(&w, m->sid, LIST_SID);
    wr_bytes(&w, m->secret, LIST_SECRET);
    wr_u16(&w, m->number);
    wr_u8(&w, m->players);
    wr_u8(&w, m->session);
    put_ways(&w, m->way, m->way6);
    wr_u16(&w, m->game_port);
    wr_u16(&w, m->query_port);
WRITER_END
READER(alive, LISTMSG_ALIVE, ListAlive)
    take_sid(&r, m->sid);
    rd_bytes(&r, m->secret, LIST_SECRET);
    m->number = (uint16_t)rd_u16(&r);
    m->players = (uint8_t)rd_range(&r, rd_u8(&r), 0, 104);
    m->session = (uint8_t)rd_range(&r, rd_u8(&r), 0, 15);
    take_ways(&r, &m->way, &m->way6);
    m->game_port = (uint16_t)rd_range(&r, rd_u16(&r), 1025, 65535);
    m->query_port = (uint16_t)rd_u16(&r);
READER_END

WRITER(alive_ok, LISTMSG_ALIVE_OK, ListAliveOk)
    wr_bytes(&w, m->sid, LIST_SID);
    wr_u16(&w, m->number);
WRITER_END
READER(alive_ok, LISTMSG_ALIVE_OK, ListAliveOk)
    take_sid(&r, m->sid);
    m->number = (uint16_t)rd_u16(&r);
READER_END

WRITER(here, LISTMSG_HERE, ListHere)
    wr_bytes(&w, m->cookie, LIST_COOKIE);
    wr_u8(&w, m->which);
    wr_bytes(&w, m->sid, LIST_SID);
    wr_bytes(&w, m->secret, LIST_SECRET);
WRITER_END
READER(here, LISTMSG_HERE, ListHere)
    rd_bytes(&r, m->cookie, LIST_COOKIE);
    m->which = (uint8_t)rd_range(&r, rd_u8(&r), LIST_HERE_QUERY, LIST_HERE_SESSION);
    take_sid(&r, m->sid);
    rd_bytes(&r, m->secret, LIST_SECRET);
READER_END

WRITER(closed, LISTMSG_CLOSED, ListClosed)
    wr_bytes(&w, m->sid, LIST_SID);
    wr_bytes(&w, m->secret, LIST_SECRET);
WRITER_END
READER(closed, LISTMSG_CLOSED, ListClosed)
    take_sid(&r, m->sid);
    rd_bytes(&r, m->secret, LIST_SECRET);
READER_END

WRITER(ask, LISTMSG_LIST, ListAsk)
    wr_bytes(&w, m->cookie, LIST_COOKIE);
    wr_bytes(&w, m->identity, 32);
    wr_u32(&w, m->epoch);
    wr_u32(&w, m->since);
    wr_u32(&w, m->until);
WRITER_END
READER(ask, LISTMSG_LIST, ListAsk)
    rd_bytes(&r, m->cookie, LIST_COOKIE);
    rd_bytes(&r, m->identity, 32);
    m->epoch = rd_u32(&r);
    m->since = rd_u32(&r);
    m->until = rd_u32(&r);
    if (m->until && m->until <= m->since) r.bad = 1;
READER_END

WRITER(meet, LISTMSG_MEET, ListMeet)
    int k;
    if (m->n < 1 || m->n > LIST_MEET_MAX) return 0;
    wr_bytes(&w, m->cookie, LIST_COOKIE);
    wr_u16(&w, m->number);
    wr_u8(&w, m->which);
    wr_u8(&w, m->n);
    for (k = 0; k < m->n; k++) {
        wr_bytes(&w, m->who[k].sid, LIST_SID);
        wr_bytes(&w, m->who[k].key, LIST_KEY_SHORT);
    }
WRITER_END
READER(meet, LISTMSG_MEET, ListMeet)
    int k;
    rd_bytes(&r, m->cookie, LIST_COOKIE);
    m->number = (uint16_t)rd_u16(&r);
    m->which = (uint8_t)rd_range(&r, rd_u8(&r), 0, 1);
    m->n = (uint8_t)rd_range(&r, rd_u8(&r), 1, LIST_MEET_MAX);
    for (k = 0; !r.bad && k < m->n; k++) {
        take_sid(&r, m->who[k].sid);
        rd_bytes(&r, m->who[k].key, LIST_KEY_SHORT);
    }
READER_END

WRITER(peer, LISTMSG_PEER, ListPeer)
    wr_bytes(&w, m->sid, LIST_SID);
    wr_bytes(&w, m->secret, LIST_SECRET);
    wr_u8(&w, m->which);
    put_addr(&w, &m->player);
WRITER_END
READER(peer, LISTMSG_PEER, ListPeer)
    take_sid(&r, m->sid);
    rd_bytes(&r, m->secret, LIST_SECRET);
    m->which = (uint8_t)rd_range(&r, rd_u8(&r), 0, 1);
    take_addr(&r, 0, &m->player);
READER_END

WRITER(met, LISTMSG_MET, ListMet)
    if (m->n < 1 || m->n > LIST_MEET_MAX) return 0;
    wr_u16(&w, m->number);
    wr_u8(&w, m->which);
    wr_u8(&w, m->n);
    wr_bytes(&w, m->state, m->n);
    put_addr(&w, &m->session);
WRITER_END
READER(met, LISTMSG_MET, ListMet)
    int k;
    m->number = (uint16_t)rd_u16(&r);
    m->which = (uint8_t)rd_range(&r, rd_u8(&r), 0, 1);
    m->n = (uint8_t)rd_range(&r, rd_u8(&r), 1, LIST_MEET_MAX);
    for (k = 0; !r.bad && k < m->n; k++) m->state[k] = (uint8_t)rd_range(&r, rd_u8(&r), LIST_MET_GONE, LIST_MET_NO_FAMILY);
    take_addr(&r, 1, &m->session);
READER_END

WRITER(refused, LISTMSG_REFUSED, ListRefused)
    wr_u8(&w, m->reason);
    wr_bytes(&w, m->what, LIST_SID);
WRITER_END
READER(refused, LISTMSG_REFUSED, ListRefused)
    m->reason = (uint8_t)rd_range(&r, rd_u8(&r), 1, LIST_REASONS);
    rd_bytes(&r, m->what, LIST_SID);
READER_END

/* ---- an announce's signature ---- */

/* What is signed: these words, so that this signature can never stand for another use of the same key, then the record
   and the address it is announced from. */
static int signed_bytes(const ListAnnounce *m, uint8_t *out, int room) {
    static const char use[] = "Open-rFactor: a server announced to the list server, 1";
    Wr w = {out, room, 0, 0};
    wr_bytes(&w, use, (int)sizeof(use));
    put_record(&w, &m->rec);
    put_addr(&w, &m->seen);
    return wr_end(&w);
}

void listmsg_sign(ListAnnounce *m, const uint8_t secret_key[64]) {
    uint8_t bytes[512];
    crypto_ed25519_sign(m->sig, secret_key, bytes, (size_t)signed_bytes(m, bytes, (int)sizeof(bytes)));
}

int listmsg_signed(const ListAnnounce *m) {
    uint8_t bytes[512];
    int n = signed_bytes(m, bytes, (int)sizeof(bytes));
    return n > 0 && crypto_ed25519_check(m->sig, m->rec.key, bytes, (size_t)n) == 0;
}

/* ---- the pages ---- */

#define PAGE_HEAD (LISTMSG_HEADER + 4 * 4 + 2 + 2 + 1)

/* Which addresses a FULL row holds; a session socket on its query socket's host gives its port alone. */
enum {
    AT_QUERY4 = 1, AT_QUERY6 = 2, AT_ALT = 4, AT_SESSION4 = 8, AT_SESSION6 = 16, AT_SESSION4_HOST = 32,
    AT_SESSION6_HOST = 64, AT_ALL = 127
};

static unsigned row_addresses(const ListRow *row) {
    unsigned at = 0;
    int f;
    for (f = 0; f < 2; f++) {
        if (row->query[f].port) at |= (unsigned)AT_QUERY4 << f;
        if (!row->session_at[f].port) continue;
        at |= (unsigned)AT_SESSION4 << f;
        if (!row->query[f].port || !na_host_eq(&row->query[f], &row->session_at[f])) at |= (unsigned)AT_SESSION4_HOST << f;
    }
    if (row->query_alt.port) at |= AT_ALT;
    return at;
}

static void put_row_addresses(Wr *w, const ListRow *row) {
    unsigned at = row_addresses(row);
    int f;
    wr_u8(w, at);
    for (f = 0; f < 2; f++) {
        if (at & (unsigned)AT_QUERY4 << f) {
            put_host(w, &row->query[f]);
            wr_u16(w, row->query[f].port);
        }
        if (at & (unsigned)AT_SESSION4_HOST << f) put_host(w, &row->session_at[f]);
        if (at & (unsigned)AT_SESSION4 << f) wr_u16(w, row->session_at[f].port);
    }
    if (at & AT_ALT) {
        put_host(w, &row->query_alt);
        wr_u16(w, row->query_alt.port);
    }
}

static void take_row_addresses(Rd *r, ListRow *row) {
    unsigned at = rd_range(r, rd_u8(r), 1, AT_ALL);
    int f;
    for (f = 0; f < 2; f++) {
        if (at & (unsigned)AT_QUERY4 << f) {
            take_host(r, f, &row->query[f]);
            row->query[f].port = (unsigned short)rd_range(r, rd_u16(r), 1, 65535);
        }
        if (at & (unsigned)AT_SESSION4_HOST << f) take_host(r, f, &row->session_at[f]);
        else if (at & (unsigned)AT_SESSION4 << f) row->session_at[f] = row->query[f];
        if (at & (unsigned)AT_SESSION4 << f) row->session_at[f].port = (unsigned short)rd_range(r, rd_u16(r), 1, 65535);
    }
    if (at & AT_ALT) {
        take_host(r, 0, &row->query_alt);
        row->query_alt.port = (unsigned short)rd_range(r, rd_u16(r), 1, 65535);
    }
    /* one way of writing each row: a server has a query address, a session's host goes with its port */
    if (!r->bad && (row_addresses(row) != at || !(at & (AT_QUERY4 | AT_QUERY6)))) r->bad = 1;
}

static void put_row(Wr *w, const ListRow *row) {
    wr_u8(w, row->kind);
    wr_u16(w, row->id);
    wr_u32(w, row->change);
    if (row->kind == LIST_ROW_GONE) return;
    wr_u8(w, row->players);
    wr_u8(w, row->session);
    if (row->kind == LIST_ROW_LIVE) return;
    wr_bytes(w, row->sid, LIST_SID);
    wr_bytes(w, row->key, LIST_KEY_SHORT);
    wr_u8(w, row->flags);
    wr_u8(w, row->platforms);
    wr_u8(w, row->max_players);
    put_ways(w, row->way, row->way6);
    wr_u16(w, row->game_port);
    put_row_addresses(w, row);
    wr_text(w, row->name, LIST_NAME_MAX);
    wr_text(w, row->track, LIST_TRACK_MAX);
    wr_text(w, row->rfm, LIST_RFM_MAX);
}

static void take_row(Rd *r, ListRow *row) {
    memset(row, 0, sizeof(*row));
    row->kind = (uint8_t)rd_range(r, rd_u8(r), LIST_ROW_FULL, LIST_ROW_GONE);
    row->id = (uint16_t)rd_u16(r);
    row->change = rd_u32(r);
    if (row->kind == LIST_ROW_GONE) return;
    row->players = (uint8_t)rd_range(r, rd_u8(r), 0, 104);
    row->session = (uint8_t)rd_range(r, rd_u8(r), 0, 15);
    if (row->kind == LIST_ROW_LIVE) return;
    take_sid(r, row->sid);
    rd_bytes(r, row->key, LIST_KEY_SHORT);
    row->flags = (uint8_t)rd_range(r, rd_u8(r), 0, LIST_F_ALL);
    row->platforms = (uint8_t)rd_range(r, rd_u8(r), 1, 7);
    row->max_players = (uint8_t)rd_range(r, rd_u8(r), 1, 104);
    take_ways(r, &row->way, &row->way6);
    row->game_port = (uint16_t)rd_range(r, rd_u16(r), 1025, 65535);
    take_row_addresses(r, row);
    rd_text(r, row->name, LIST_NAME_MAX);
    rd_text(r, row->track, LIST_TRACK_MAX);
    rd_text(r, row->rfm, LIST_RFM_MAX);
}

void listmsg_page_begin(ListPageWriter *w, uint8_t *data, int room) {
    w->data = data;
    w->room = room < LISTMSG_MTU ? room : LISTMSG_MTU;
    w->size = PAGE_HEAD;
    w->rows = 0;
}

int listmsg_page_row(ListPageWriter *w, const ListRow *row) {
    Wr at = {w->data + w->size, w->room - w->size, 0, 0};
    if (w->rows >= 255) return 0;
    put_row(&at, row);
    if (!wr_end(&at)) return 0;
    w->size += at.at;
    w->rows++;
    return 1;
}

int listmsg_page_end(ListPageWriter *page, const ListPage *m) {
    Wr w = {page->data, page->room, 0, 0};
    put_header(&w, LISTMSG_PAGE);
    wr_u32(&w, m->epoch);
    wr_u32(&w, m->from);
    wr_u32(&w, m->upto);
    wr_u32(&w, m->last);
    wr_u16(&w, m->servers);
    wr_u16(&w, m->others);
    wr_u8(&w, (unsigned)page->rows);
    return w.bad ? 0 : page->size;
}

int listmsg_next_row(const uint8_t *data, int size, int *at, ListRow *row) {
    Rd r = {data, size, *at ? *at : PAGE_HEAD, 0};
    if (r.at >= size) return 0;
    take_row(&r, row);
    *at = r.at;
    return !r.bad;
}

int listmsg_read_page(const uint8_t *data, int size, ListPage *m) {
    Rd r = {data, size, 0, 0};
    ListRow row;
    int k;
    memset(m, 0, sizeof(*m));
    if (!data || size > LISTMSG_MTU) return 0;
    take_header(&r, LISTMSG_PAGE);
    m->epoch = rd_u32(&r);
    m->from = rd_u32(&r);
    m->upto = rd_u32(&r);
    m->last = rd_u32(&r);
    m->servers = (uint16_t)rd_u16(&r);
    m->others = (uint16_t)rd_u16(&r);
    m->rows = (int)rd_u8(&r);
    if (m->from > m->upto || m->upto > m->last) r.bad = 1;
    for (k = 0; !r.bad && k < m->rows; k++) {
        take_row(&r, &row);
        if (row.change <= m->from || row.change > m->upto) r.bad = 1;
    }
    return rd_end(&r);
}
