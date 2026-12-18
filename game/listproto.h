/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The messages between the game and the list server (docs/MULTIPLAYER.md, "The list server"):
   written once for both programs, the game's side being listclient.c. One UDP datagram is one message, at most 1200
   bytes, little-endian, every field bounded: a reader takes the whole datagram exactly or nothing of it.

   This format has its own magic and its own version, apart from the game's protocol (netproto.h): the list server knows
   a server's version by the 32 bytes of its network identity, which it compares and never interprets, so that a new
   version of the game needs no new list server.

   The cookie. Nothing is kept for an address, and no answer is larger than its question, until that address has proved
   that it receives what is sent to it: HELLO is padded, WELCOME (smaller) gives a cookie made of the address, every
   later question carries it. A cookie too old is answered REFUSED (LIST_NO_COOKIE): HELLO again. */
#pragma once

#include "plat.h"

#include <stdint.h>

#define LISTMSG_VERSION 1
#define LISTMSG_MTU 1200
#define LISTMSG_HEADER 6 /* "ORFL", the version, the kind */
/* The list server's two UDP ports (the numbers of the game's own matchmaker). Both answer everything; a machine asks
   both so that a router giving another port to each address it sends to shows itself. */
#define LIST_PORT 39002
#define LIST_PORT_SECOND 39001

enum {
    LISTMSG_HELLO = 1,    /* any socket -> the list server: who sees me, and how */
    LISTMSG_WELCOME = 2,  /* its answer: the address it was asked from, the cookie of that address */
    LISTMSG_TEST = 3,     /* the Hosting Test: send to these two ports of the address you see me at */
    LISTMSG_PROBE = 4,    /* what is sent there, from a port that never spoke to this machine */
    LISTMSG_ANNOUNCE = 5, /* a server's query socket: its record, signed */
    LISTMSG_CHECK = 6,    /* the list server calls it back before it shows it */
    LISTMSG_CHECKED = 7,  /* the server's answer */
    LISTMSG_LISTED = 8,   /* it is shown: its registration's secret, open servers as introducers */
    LISTMSG_ALIVE = 9,    /* a server's sign of life, with what changes often */
    LISTMSG_ALIVE_OK = 10,
    LISTMSG_HERE = 11,    /* another address of a server: its session socket's, or its query socket's second one */
    LISTMSG_CLOSED = 12,  /* a server closes */
    LISTMSG_LIST = 13,    /* a player: the changes since the last one he knows */
    LISTMSG_PAGE = 14,    /* the rows changed, the servers gone */
    LISTMSG_MEET = 15,    /* a player: tell these servers to open their routers' way towards me */
    LISTMSG_PEER = 16,    /* the list server tells the server: the player's address as it saw it */
    LISTMSG_MET = 17,     /* and the player: which servers were told */
    LISTMSG_REFUSED = 18,
    LISTMSG_KINDS = 18
};

/* A refusal's reason. */
enum {
    LIST_NO_COOKIE = 1,   /* the cookie is too old, or another address's: HELLO again */
    LIST_UNKNOWN = 2,     /* this server is not known here (the list server started again): announce again */
    LIST_TOO_MANY = 3,    /* too many questions, or servers, from this address */
    LIST_FULL = 4,        /* the list server has no room left */
    LIST_BLOCKED = 5,     /* blocked by the list server's keeper */
    LIST_BAD_RECORD = 6,  /* the record's signature, its address or its serial does not hold */
    LIST_OTHER_FORMAT = 7,/* another version of these messages */
    LIST_REASONS = 7
};

#define LIST_HELLO_SIZE 64 /* HELLO's whole datagram, padded: never smaller than WELCOME */
#define LIST_COOKIE 16
#define LIST_SECRET 16
#define LIST_NONCE 8
#define LIST_SID 8
#define LIST_KEY 32
#define LIST_KEY_SHORT 8 /* a key's first bytes, enough to know a row again */
#define LIST_SIG 64
#define LIST_NAME_MAX 31
#define LIST_TRACK_MAX 31
#define LIST_RFM_MAX 19
#define LIST_MEET_MAX 32
#define LIST_INTRODUCERS 3
#define LIST_PAGES_MAX 16 /* pages sent for one LIST */

typedef struct ListHello {
    uint8_t nonce[LIST_NONCE];
} ListHello;

typedef struct ListWelcome {
    uint8_t nonce[LIST_NONCE]; /* the question's */
    uint8_t cookie[LIST_COOKIE];
    PlatAddr seen;             /* the address the question came from */
    uint32_t epoch;            /* drawn at the list server's start: another one means it knows nobody any more */
} ListWelcome;

typedef struct ListTest {
    uint8_t cookie[LIST_COOKIE];
    uint8_t nonce[LIST_NONCE];
    uint16_t port[2]; /* the session's, the query's: 1025..65535 */
} ListTest;

/* A probe's place: the two ports of the test, then the socket that asked (the list server took the test). */
enum { LIST_PROBE_SESSION = 0, LIST_PROBE_QUERY = 1, LIST_PROBE_ASKER = 2 };
typedef struct ListProbe {
    uint8_t nonce[LIST_NONCE];
    uint8_t which;
} ListProbe;

/* What a server is. */
enum {
    LIST_F_PASSWORD = 1,
    LIST_F_DEDICATED = 2,
    LIST_F_DOWNLOADS = 4,
    LIST_F_ALL = 7
};
typedef struct ListRecord {
    uint8_t sid[LIST_SID];     /* this opening's identifier, never all zero */
    uint8_t key[LIST_KEY];     /* the host's public key: signs this record */
    uint8_t identity[32];      /* its network identity */
    uint32_t serial;           /* grows at each announce of this opening */
    uint8_t flags;             /* LIST_F_* */
    uint8_t platforms;         /* ~Accept Platforms: bits 1 PC, 2 Vita, 4 Android */
    uint8_t players, max_players;
    uint8_t session;           /* 0..15 */
    uint8_t way, way6;         /* netproto.h's NET_WAY_*, 0..3 */
    uint16_t game_port;        /* its session's port, or the one its router opened for it */
    uint16_t query_port;       /* its query port as its router opened it, 0 the one it is seen at */
    char name[LIST_NAME_MAX + 1], track[LIST_TRACK_MAX + 1], rfm[LIST_RFM_MAX + 1];
} ListRecord;

typedef struct ListAnnounce {
    uint8_t cookie[LIST_COOKIE];
    ListRecord rec;
    PlatAddr seen;             /* its address as WELCOME told it: signed with the record, so that a copy of it sent from
                                  elsewhere is refused */
    uint8_t sig[LIST_SIG];
    uint8_t nonce[LIST_NONCE]; /* LISTED gives it back: nobody else can answer in the list server's place */
} ListAnnounce;

/* CHECK and CHECKED. */
typedef struct ListCheck {
    uint8_t sid[LIST_SID];
    uint8_t number[LIST_NONCE];
} ListCheck;

typedef struct ListListed {
    uint8_t sid[LIST_SID];
    uint8_t nonce[LIST_NONCE];   /* the announce's */
    uint8_t secret[LIST_SECRET]; /* known to this server and the list server alone: PEER carries it */
    uint8_t intro_n;             /* 0..LIST_INTRODUCERS */
    PlatAddr intro[LIST_INTRODUCERS];
} ListListed;

typedef struct ListAlive {
    uint8_t sid[LIST_SID];
    uint8_t secret[LIST_SECRET];
    uint16_t number;             /* ALIVE_OK gives it back */
    uint8_t players, session, way, way6;
    uint16_t game_port, query_port;
} ListAlive;

typedef struct ListAliveOk {
    uint8_t sid[LIST_SID];
    uint16_t number;
} ListAliveOk;

enum { LIST_HERE_QUERY = 0, LIST_HERE_SESSION = 1 };
typedef struct ListHere {
    uint8_t cookie[LIST_COOKIE];
    uint8_t which;
    uint8_t sid[LIST_SID];
    uint8_t secret[LIST_SECRET];
} ListHere;

typedef struct ListClosed {
    uint8_t sid[LIST_SID];
    uint8_t secret[LIST_SECRET];
} ListClosed;

typedef struct ListAsk {
    uint8_t cookie[LIST_COOKIE];
    uint8_t identity[32];
    uint32_t epoch;              /* the list server's start the numbers below belong to */
    uint32_t since, until;       /* the changes after since, up to until (0: to the last one) */
} ListAsk;

/* A page's rows. Every change of the list has a number, which only grows; a row carries the number of its server's last
   change. id is its place in the list server's table: a LIVE or GONE row names its server by it. */
enum { LIST_ROW_FULL = 1, LIST_ROW_LIVE = 2, LIST_ROW_GONE = 3 };
typedef struct ListRow {
    uint8_t kind;
    uint16_t id;
    uint32_t change;
    uint8_t players, session;                /* FULL and LIVE; the rest FULL only */
    uint8_t sid[LIST_SID], key[LIST_KEY_SHORT];
    uint8_t flags, platforms, max_players, way, way6;
    uint16_t game_port;
    PlatAddr query[2];                       /* its query socket in IPv4, in IPv6 (port 0: none) */
    PlatAddr query_alt;                      /* its other public IPv4 address (a line of two), port 0 none */
    PlatAddr session_at[2];                  /* its session socket as the list server sees it, port 0 not seen */
    char name[LIST_NAME_MAX + 1], track[LIST_TRACK_MAX + 1], rfm[LIST_RFM_MAX + 1];
} ListRow;

typedef struct ListPage {
    uint32_t epoch;
    uint32_t from, upto, last;   /* this page holds every change after from, up to upto; last: the list's last one */
    uint16_t servers, others;    /* the servers of the asker's identity, of any other */
    int rows;
} ListPage;

/* A server as a player names it: its identifier and its key's first bytes, a copied identifier being another row. */
typedef struct ListWho {
    uint8_t sid[LIST_SID], key[LIST_KEY_SHORT];
} ListWho;

typedef struct ListMeet {
    uint8_t cookie[LIST_COOKIE];
    uint16_t number;             /* MET gives it back */
    uint8_t which;               /* 0 the list's socket asks, 1 the session's (a join) */
    uint8_t n;                   /* 1..LIST_MEET_MAX */
    ListWho who[LIST_MEET_MAX];
} ListMeet;

typedef struct ListPeer {
    uint8_t sid[LIST_SID];
    uint8_t secret[LIST_SECRET];
    uint8_t which;
    PlatAddr player;
} ListPeer;

enum { LIST_MET_GONE = 0, LIST_MET_TOLD = 1, LIST_MET_NO_FAMILY = 2 };
typedef struct ListMet {
    uint16_t number;
    uint8_t which, n;
    uint8_t state[LIST_MEET_MAX]; /* LIST_MET_*, in the question's order */
    PlatAddr session;             /* a join: the server's session socket as seen, port 0 not known */
} ListMet;

typedef struct ListRefused {
    uint8_t reason;
    uint8_t what[LIST_SID];      /* the server's sid, or the question's nonce, or zeros */
} ListRefused;

/* The message's kind (1..LISTMSG_KINDS); 0: not of this protocol; -1: another version of it. */
int listmsg_kind(const uint8_t *data, int size);

/* Each writer gives the datagram's size (0: no room), each reader 1 when the whole datagram holds. */
#define LISTMSG(name, Type) \
    int listmsg_write_##name(uint8_t *data, int room, const Type *m); \
    int listmsg_read_##name(const uint8_t *data, int size, Type *m);
LISTMSG(hello, ListHello)
LISTMSG(welcome, ListWelcome)
LISTMSG(test, ListTest)
LISTMSG(probe, ListProbe)
LISTMSG(announce, ListAnnounce)
LISTMSG(check, ListCheck)
LISTMSG(checked, ListCheck)
LISTMSG(listed, ListListed)
LISTMSG(alive, ListAlive)
LISTMSG(alive_ok, ListAliveOk)
LISTMSG(here, ListHere)
LISTMSG(closed, ListClosed)
LISTMSG(ask, ListAsk)
LISTMSG(meet, ListMeet)
LISTMSG(peer, ListPeer)
LISTMSG(met, ListMet)
LISTMSG(refused, ListRefused)
#undef LISTMSG

/* An announce signed with the host's key (secret_key: Ed25519's 64 bytes), and checked: 1 the record and the address it
   names are signed by the record's own key. */
void listmsg_sign(ListAnnounce *m, const uint8_t secret_key[64]);
int listmsg_signed(const ListAnnounce *m);

/* A page written row by row: begun, each row added while there is room (1 added), ended (the datagram's size). Read the
   same way: its head (1 whole: every row was checked), then each row, 0 after the last. */
typedef struct ListPageWriter {
    uint8_t *data;
    int room, size, rows;
} ListPageWriter;
void listmsg_page_begin(ListPageWriter *w, uint8_t *data, int room);
int listmsg_page_row(ListPageWriter *w, const ListRow *row);
int listmsg_page_end(ListPageWriter *w, const ListPage *page);
int listmsg_read_page(const uint8_t *data, int size, ListPage *page);
int listmsg_next_row(const uint8_t *data, int size, int *at, ListRow *row);
