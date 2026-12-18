/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuzz targets of the list server's messages and of the game's side of them (docs/MULTIPLAYER.md, "The list
   server"): the readers of game/listproto.c, and game/listclient.c fed as it is on the network. */
#include "netfuzz.h"

#include "hex.h"
#include "listclient.h"
#include "listfile.h"
#include "listproto.h"
#include "netaddr.h"
#include "third_party/monocypher/monocypher-ed25519.h"

#include <stdio.h>
#include <string.h>

PlatAddr listfuzz_address(int i) {
    PlatAddr a;
    memset(&a, 0, sizeof(a));
    a.port = (unsigned short)(34000 + i);
    if (i & 1) {
        a.v6 = 1;
        a.ip[0] = 0x2a, a.ip[1] = 0x01, a.ip[2] = (unsigned char)i, a.ip[15] = (unsigned char)(i + 1);
    } else {
        a.ip[0] = 198, a.ip[1] = 51, a.ip[2] = 100, a.ip[3] = (unsigned char)(i + 1);
    }
    return a;
}

/* ---- the samples ---- */

static void fill(void *out, size_t n, int from) {
    size_t i;
    for (i = 0; i < n; i++) ((uint8_t *)out)[i] = (uint8_t)(from + (int)i);
}

static void sample_record(ListRecord *r) {
    memset(r, 0, sizeof(*r));
    fill(r->sid, sizeof(r->sid), 1);
    fill(r->key, sizeof(r->key), 40);
    fill(r->identity, sizeof(r->identity), 90);
    r->serial = 7, r->flags = LIST_F_PASSWORD, r->platforms = 3, r->players = 4, r->max_players = 20, r->session = 5;
    r->way = 1, r->way6 = 2, r->game_port = 34297, r->query_port = 34397;
    memcpy(r->name, "A server", 9);
    memcpy(r->track, "Brianza Classic", 16);
    memcpy(r->rfm, "OWChallenge06", 14);
}

static int sample_page(uint8_t *out, int room) {
    ListPageWriter w;
    ListPage page;
    ListRow row;
    ListRecord record;
    sample_record(&record);
    listmsg_page_begin(&w, out, room);
    memset(&row, 0, sizeof(row));
    row.kind = LIST_ROW_FULL, row.id = 3, row.change = 11, row.players = 4, row.session = 5;
    memcpy(row.sid, record.sid, LIST_SID);
    memcpy(row.key, record.key, LIST_KEY_SHORT);
    row.flags = 1, row.platforms = 7, row.max_players = 20, row.way = 1, row.way6 = 2, row.game_port = 34297;
    row.query[0] = listfuzz_address(2), row.query[1] = listfuzz_address(3);
    row.query_alt = listfuzz_address(4);
    row.session_at[0] = listfuzz_address(2), row.session_at[1] = listfuzz_address(5);
    memcpy(row.name, "A server", 9);
    memcpy(row.track, "Brianza Classic", 16);
    memcpy(row.rfm, "OWChallenge06", 14);
    must(listmsg_page_row(&w, &row), "the list's sample page has no room");
    row.kind = LIST_ROW_LIVE, row.id = 4, row.change = 12;
    must(listmsg_page_row(&w, &row), "the list's sample page has no room");
    row.kind = LIST_ROW_GONE, row.id = 5, row.change = 13;
    must(listmsg_page_row(&w, &row), "the list's sample page has no room");
    memset(&page, 0, sizeof(page));
    page.epoch = 77, page.from = 10, page.upto = 13, page.last = 13, page.servers = 2, page.others = 1;
    return listmsg_page_end(&w, &page);
}

/* What only one kind of message holds. */
static int sample_of(int kind, uint8_t *out, int room) {
    static union {
        ListHello hello; ListWelcome welcome; ListTest test; ListProbe probe; ListAnnounce announce; ListCheck check;
        ListListed listed; ListAlive alive; ListAliveOk alive_ok; ListHere here; ListClosed closed; ListAsk ask;
        ListMeet meet; ListPeer peer; ListMet met; ListRefused refused;
    } m;
    fill(&m, sizeof(m), 1);
    switch (kind) {
    case LISTMSG_HELLO: return listmsg_write_hello(out, room, &m.hello);
    case LISTMSG_WELCOME:
        m.welcome.seen = listfuzz_address(0);
        return listmsg_write_welcome(out, room, &m.welcome);
    case LISTMSG_TEST:
        m.test.port[0] = 34297, m.test.port[1] = 34397;
        return listmsg_write_test(out, room, &m.test);
    case LISTMSG_PROBE:
        m.probe.which = LIST_PROBE_QUERY;
        return listmsg_write_probe(out, room, &m.probe);
    case LISTMSG_ANNOUNCE:
        sample_record(&m.announce.rec);
        m.announce.seen = listfuzz_address(0);
        return listmsg_write_announce(out, room, &m.announce);
    case LISTMSG_CHECK: return listmsg_write_check(out, room, &m.check);
    case LISTMSG_CHECKED: return listmsg_write_checked(out, room, &m.check);
    case LISTMSG_LISTED:
        m.listed.intro_n = 2, m.listed.intro[0] = listfuzz_address(2), m.listed.intro[1] = listfuzz_address(3);
        return listmsg_write_listed(out, room, &m.listed);
    case LISTMSG_ALIVE:
        m.alive.players = 5, m.alive.session = 3, m.alive.way = 2, m.alive.way6 = 1, m.alive.game_port = 34297;
        return listmsg_write_alive(out, room, &m.alive);
    case LISTMSG_ALIVE_OK: return listmsg_write_alive_ok(out, room, &m.alive_ok);
    case LISTMSG_HERE:
        m.here.which = LIST_HERE_SESSION;
        return listmsg_write_here(out, room, &m.here);
    case LISTMSG_CLOSED: return listmsg_write_closed(out, room, &m.closed);
    case LISTMSG_LIST:
        m.ask.since = 3, m.ask.until = 0;
        return listmsg_write_ask(out, room, &m.ask);
    case LISTMSG_PAGE: return sample_page(out, room);
    case LISTMSG_MEET:
        m.meet.which = 1, m.meet.n = 2;
        return listmsg_write_meet(out, room, &m.meet);
    case LISTMSG_PEER:
        m.peer.which = 1, m.peer.player = listfuzz_address(5);
        return listmsg_write_peer(out, room, &m.peer);
    case LISTMSG_MET:
        m.met.which = 1, m.met.n = 2, m.met.state[0] = 1, m.met.state[1] = 2, m.met.session = listfuzz_address(2);
        return listmsg_write_met(out, room, &m.met);
    default:
        m.refused.reason = LIST_UNKNOWN;
        return listmsg_write_refused(out, room, &m.refused);
    }
}

int listfuzz_sample(int i, uint8_t *out, int room) {
    return i >= 0 && i < LISTMSG_KINDS ? sample_of(i + 1, out, room) : 0;
}

/* ---- the readers ---- */

/* A datagram taken is written again byte for byte: every message has one way of being written. */
static void same_again(const uint8_t *data, int size, const uint8_t *again, int n) {
    must(n == size && memcmp(data, again, (size_t)n) == 0, "a list message taken is not the one it writes");
}

static int page_taken(const uint8_t *data, int size) {
    uint8_t again[LISTMSG_MTU];
    ListPageWriter w;
    ListPage page;
    ListRow row;
    int at = 0, rows = 0;
    if (!listmsg_read_page(data, size, &page)) return 0;
    listmsg_page_begin(&w, again, (int)sizeof(again));
    while (listmsg_next_row(data, size, &at, &row)) {
        must(at <= size, "a list page's row read past its end");
        must(listmsg_page_row(&w, &row), "a list page's row does not fit again");
        rows++;
    }
    must(rows == page.rows, "a list page's rows miscounted");
    same_again(data, size, again, listmsg_page_end(&w, &page));
    return 1;
}

#define READ_AGAIN(name, Type) do { \
        Type m_; \
        uint8_t again_[LISTMSG_MTU]; \
        if (listmsg_read_##name(data, size, &m_)) { \
            taken++; \
            same_again(data, size, again_, listmsg_write_##name(again_, (int)sizeof(again_), &m_)); \
        } \
    } while (0)

int listfuzz_message(const uint8_t *data, int size) {
    int taken = 0;
    READ_AGAIN(hello, ListHello);
    READ_AGAIN(welcome, ListWelcome);
    READ_AGAIN(test, ListTest);
    READ_AGAIN(probe, ListProbe);
    READ_AGAIN(announce, ListAnnounce);
    READ_AGAIN(check, ListCheck);
    READ_AGAIN(checked, ListCheck);
    READ_AGAIN(listed, ListListed);
    READ_AGAIN(alive, ListAlive);
    READ_AGAIN(alive_ok, ListAliveOk);
    READ_AGAIN(here, ListHere);
    READ_AGAIN(closed, ListClosed);
    READ_AGAIN(ask, ListAsk);
    READ_AGAIN(meet, ListMeet);
    READ_AGAIN(peer, ListPeer);
    READ_AGAIN(met, ListMet);
    READ_AGAIN(refused, ListRefused);
    taken += page_taken(data, size);
    must(taken <= 1, "a datagram taken as two list messages");
    must(!taken || listmsg_kind(data, size) > 0, "a list message taken without its header");
    return taken;
}

/* ---- the signed file ---- */

/* A file taken is written again byte for byte, and no byte of it can change. */
int listfuzz_file(const uint8_t *data, int size) {
    static const char use[] = "Open-rFactor: the addresses of its list servers, 1";
    static uint8_t secret[64], key[1][32];
    char text[LISTFILE_MAX + 1], again[LISTFILE_MAX + 1], hex[129], why[160];
    uint8_t bytes[sizeof(use) + sizeof(text)], sig[64], seed[32];
    ListFile f;
    size_t n, body;
    if (!key[0][0]) {
        fill(seed, sizeof(seed), 3);
        crypto_ed25519_key_pair(secret, key[0], seed);
    }
    /* as it came: never signed by that key */
    must(!listfile_read((const char *)data, (size_t)size, (const uint8_t (*)[32])key, 1, &f, why, sizeof(why)),
         "a list servers' file taken without its signature");
    if (size > LISTFILE_MAX - 256) return 0;
    memcpy(text, data, (size_t)size);
    hex_text(key[0], 32, hex);
    body = (size_t)size + (size_t)snprintf(text + size, sizeof(text) - (size_t)size, "key %s\n", hex);
    memcpy(bytes, use, sizeof(use));
    memcpy(bytes + sizeof(use), text, body);
    crypto_ed25519_sign(sig, secret, bytes, sizeof(use) + body);
    hex_text(sig, 64, hex);
    n = body + (size_t)snprintf(text + body, sizeof(text) - body, "signature %s\n", hex);
    if (!listfile_read(text, n, (const uint8_t (*)[32])key, 1, &f, why, sizeof(why))) {
        must(why[0] != 0, "a list servers' file refused without a word");
        return 0;
    }
    must(listfile_write(&f, secret, again, sizeof(again)) == n && memcmp(text, again, n) == 0,
         "a list servers' file taken is not the one it writes");
    text[(size_t)size / 2] ^= 1;
    must(!listfile_read(text, n, (const uint8_t (*)[32])key, 1, &f, why, sizeof(why)),
         "a list servers' file taken with a byte changed");
    return 1;
}

/* ---- the game's side ---- */

/* The machine the client speaks for: the numbers it last drew for each socket and what it last announced, so that an
   input can be given the answer's right ones and reach what stands behind them. */
static struct {
    int on;
    double now;
    uint8_t hello[LC_SOCKETS][LIST_NONCE];
    uint8_t test[LIST_NONCE], announce[LIST_NONCE], sid[LIST_SID], secret[LIST_SECRET];
    uint8_t meet[2][2]; /* a MEET's number as written */
    int rows;
    uint32_t drawn;
    ListRecord record;
} C;

static int client_speaks(int socket, int v6) {
    return socket != LC_TEST || !v6;
}

static void client_send(int socket, const PlatAddr *to, const uint8_t *data, int size) {
    ListHello hello;
    ListTest test;
    ListAnnounce announce;
    ListMeet meet;
    PlatAddr one = listfuzz_address(0), two = listfuzz_address(1);
    must(size > 0 && size <= LISTMSG_MTU, "the list's client sends too large a datagram");
    must(na_host_eq(to, &one) || na_host_eq(to, &two), "the list's client sends to someone else than a list server");
    must(listfuzz_message(data, size) == 1, "the list's client sends what no reader takes");
    if (listmsg_read_hello(data, size, &hello)) memcpy(C.hello[socket], hello.nonce, LIST_NONCE);
    if (listmsg_read_test(data, size, &test)) memcpy(C.test, test.nonce, LIST_NONCE);
    if (listmsg_read_announce(data, size, &announce)) memcpy(C.announce, announce.nonce, LIST_NONCE);
    if (listmsg_read_meet(data, size, &meet)) memcpy(C.meet[meet.which], data + LISTMSG_HEADER + LIST_COOKIE, 2);
}

static void client_row(const ListRow *row) {
    must(row->kind == LIST_ROW_FULL && row->name[LIST_NAME_MAX] == 0 && (row->query[0].port || row->query[1].port),
         "the list's client gives a row without a name or an address");
    C.rows++;
}

static void client_live(const ListWho *who, int players, int session) {
    (void)who;
    must(players >= 0 && players <= 104 && session >= 0 && session <= 15, "the list's client gives a row out of bounds");
}

static void client_gone(const ListWho *who) {
    (void)who;
    C.rows--;
}

static void client_peer(int socket, const PlatAddr *player) {
    must((socket == LC_QUERY || socket == LC_SESSION) && player->port, "the list's client names a player without address");
}

static void client_address(const PlatAddr *a) {
    (void)a;
}

static void client_sign(ListAnnounce *m) {
    memset(m->sig, 0x5A, sizeof(m->sig));
}

static void client_random(void *out, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        C.drawn = C.drawn * 1103515245u + 12345u;
        ((uint8_t *)out)[i] = (uint8_t)(C.drawn >> 16);
    }
}

static void client_log(const char *line) {
    must(strlen(line) < 400, "the list's client logs too long a line");
}

static void client_start(void) {
    static const ListClientIo io = {client_speaks, client_send, client_row, client_live, client_gone, client_peer,
                                    client_address, client_address, client_sign, client_random, client_log};
    ListPlace place[2];
    int i;
    for (i = 0; i < 2; i++) {
        place[i].at[0] = place[i].at[1] = listfuzz_address(i);
        place[i].at[0].port = LIST_PORT, place[i].at[1].port = LIST_PORT_SECOND;
    }
    sample_record(&C.record);
    memcpy(C.sid, C.record.sid, LIST_SID);
    fill(C.secret, sizeof(C.secret), 130);
    listclient_start(&io, C.record.identity, 15.0);
    listclient_places(place, 2);
    C.now = 10.0;
    C.on = 1;
}

/* What the machine does between two datagrams. */
static void client_does(int what) {
    static const uint16_t ports[2] = {34297, 34397};
    ListWho who;
    memcpy(who.sid, C.sid, LIST_SID);
    memcpy(who.key, C.record.key, LIST_KEY_SHORT);
    switch (what) {
    case 1: listclient_open(C.now); break;
    case 2: C.record.players = (uint8_t)((C.record.players + 1) % 20), listclient_announce(&C.record, C.now); break;
    case 3: listclient_meet(&who, 1, LC_IPV4 | LC_IPV6); break;
    case 4: listclient_join(&who, C.now); break;
    case 5: listclient_test(ports, ports); break;
    case 6: listclient_moved((int)(C.drawn % LC_SOCKETS)); break;
    case 7:
        if (C.drawn % 5 == 0) listclient_close(), listclient_join(0, C.now), listclient_announce(0, C.now), C.rows = 0;
        break;
    default: break;
    }
}

/* The right numbers put where this kind of answer holds them. */
static void answer_right(uint8_t *data, int size, int socket) {
    uint8_t *body = data + LISTMSG_HEADER;
    int room = size - LISTMSG_HEADER;
    switch (listmsg_kind(data, size)) {
    case LISTMSG_WELCOME: if (room >= LIST_NONCE) memcpy(body, C.hello[socket], LIST_NONCE); break;
    case LISTMSG_PROBE: if (room >= LIST_NONCE) memcpy(body, C.test, LIST_NONCE); break;
    case LISTMSG_CHECK:
    case LISTMSG_ALIVE_OK: if (room >= LIST_SID) memcpy(body, C.sid, LIST_SID); break;
    case LISTMSG_LISTED:
        if (room < LIST_SID + LIST_NONCE + LIST_SECRET) break;
        memcpy(body, C.sid, LIST_SID);
        memcpy(body + LIST_SID, C.announce, LIST_NONCE);
        memcpy(body + LIST_SID + LIST_NONCE, C.secret, LIST_SECRET);
        break;
    case LISTMSG_PEER:
        if (room < LIST_SID + LIST_SECRET) break;
        memcpy(body, C.sid, LIST_SID);
        memcpy(body + LIST_SID, C.secret, LIST_SECRET);
        break;
    case LISTMSG_MET: if (room >= 3) memcpy(body, C.meet[body[2] & 1], 2); break;
    default: break;
    }
}

int listfuzz_client(const uint8_t *data, int size) {
    uint8_t copy[LISTMSG_MTU + 64];
    PlatAddr from;
    ListClientState state;
    PlatAddr seen[4];
    int how, socket, n, taken;
    if (!C.on) client_start();
    if (size < 1) return 0;
    how = data[0];
    socket = (how >> 2 & 3) % LC_SOCKETS;
    n = size - 1 < (int)sizeof(copy) ? size - 1 : (int)sizeof(copy);
    memcpy(copy, data + 1, (size_t)n);
    from = listfuzz_address(how & 1);
    from.port = how & 2 ? LIST_PORT_SECOND : LIST_PORT;
    C.drawn += (uint32_t)how + 1;
    C.now += 0.1 * (double)(C.drawn >> 16 & 7);
    client_does(how >> 5);
    listclient_frame(C.now);
    if (how & 16) answer_right(copy, n, socket);
    taken = listclient_input(socket, &from, copy, n, C.now);
    listclient_frame(C.now);
    listclient_state(&state);
    must(state.places == 2 && state.servers >= 0 && state.others >= 0, "the list's client lost its list servers");
    must(listclient_seen(socket, how & 1, seen, 4) <= 4, "the list's client has too many addresses of a socket");
    return taken;
}
