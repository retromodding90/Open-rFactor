/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the multiplayer's downloads (netdl.c and netdl_*.c) share and nothing else reads: the client's
   state C, its items, and the functions one of these files calls in another. */
#pragma once

#include "netdl.h"
#include "common.h"
#include "modfs.h"
#include "netarc.h"
#include "nethash.h"
#include "netwire.h"
#include "plat.h"
#include "netflow.h"

#include <zlib.h>

#define GIB_4 4294967295ull

typedef struct DMem {
    uint64_t lh, csize, usize;
    uint32_t crc;
    uint16_t method;
    uint32_t path;     /* its path under the game's folder as mounted (in the table's pool), 0 none: a folder, outside
                          the mounts, set aside by its name, or a member another of the same path follows */
    uint8_t game;      /* its path under GameData or rFm: what a session reads of the server's (modfs.h's views) */
    uint8_t send;      /* DM_*: whether it may travel */
} DMem;
enum { DM_OFF = 0, DM_OK = 1, DM_HELD = 2 };
typedef struct DirTab {
    DMem *m;           /* in the directory's order */
    int n;
    char *pool;        /* the paths, each ended by a zero (offset 0: "") */
    size_t pool_n, pool_cap;
    uint64_t size, cd_off;
    char program[96];  /* its first member that is a program, "" none */
} DirTab;

typedef struct ZipW {
    int fd;
    uint64_t at;     /* the bytes of the archive so far (written or in the buffer) */
    int n, cap;
    struct {
        char name[NET_DL_PATH + 1];
        uint32_t crc, csize, usize, off;
        uint16_t method;
    } *e;
    uint8_t *buf;
    size_t bn;
} ZipW;

#define REPLAY_ITEM (NET_DL_ITEMS - 1)

typedef struct CItem {
    NetDlItem off;
    int wanted, refused, credit, done;
    char key[17];    /* its download's key: the digest of its missing files (a download that stopped goes on under it) */
    uint64_t kept;   /* the bytes a download that stopped left of it in Mods/Downloading (its files checked, its last one begun) */
    NetDlEntry *e;
    uint8_t *have;   /* per file: 1 its manifest entry came */
    int got;         /* manifest entries received */
    int *miss, nmiss;/* the files this machine lacks */
    char authors[NET_DL_TEXT + 1], source[NET_DL_TEXT + 1];
    int total;
    /* protocol 21 (docs/MULTIPLAYER.md, "Same name, other content"): its files here that differ from the server's (the
       others of its download are missing here), the files of it the server cannot send (its credit), its archive under
       Mods once kept or found again (the session reads it first) */
    int differs, held;
    char held_text[NET_DL_TEXT + 1];
    char zrel[MODFS_SESSION_PATH];
    /* protocol 22: a part of the members of an archive of the server's that differs from this machine's of its name (its
       id NET_DL_CHUNK0 + n): the archive (C.arc), its members' places in the server's directory; its key is the
       digest of those members as the directory gives them (diff_key), its copy Mods/Servers/<key>/ */
    int chunk, carc, mn;
    int *midx;
    NetDlRange *ask_r;          /* its MEMBERS' runs, sent as the reliable layer takes them (diff_pump) */
    int ask_rn, ask_part, ask_parts;
} CItem;

/* An archive the offer names (the client's side of netarc.h). */
typedef struct CArc {
    int announced, is_whole, wanted, kind, state;
    /* protocol 21: this machine has it the same (its name and its fingerprint: its size and its directory's SHA-256) at
       rel under Mods (its own, or a copy a download made), or will (wanted: rel is where it goes); clash: another of
       that name here and the server cannot send it whole (1 its fingerprint differs: the join refused; 2 the server
       has no fingerprint of it: its items' files compared one by one decide) */
    int same, clash;
    char rel[MODFS_SESSION_PATH];
    /* this machine's own archive of that name (its path under Mods: the top or a category, modfs_find_archive),
       "" none */
    char own[MODFS_SESSION_PATH];
    char name[NET_DL_NAME + 1], why[NET_DL_TEXT + 1];
    uint64_t size, amask, members;
    uint8_t sha[32], cdsha[32], mapsha[32];
    uint32_t n;                 /* its pieces */
    uint8_t *blob;              /* its map as it comes */
    size_t blob_n, blob_got;
    NetArcRec *rec;
    uint64_t cd_off;
    int16_t *src;               /* per piece: the index's archive it comes from (src_off in it), -1 from the server */
    uint64_t *src_off;
    uint64_t need, kept;        /* the bytes to receive; those from this machine */
    uint32_t done0;             /* pieces a download that stopped wrote and checked */
    int fd, rfd;                /* its part (written in order); the older archive */
    uint32_t i;                 /* the piece being written */
    uint64_t off_in;
    NetSha256 whole, piece;
    uint32_t jdone;             /* the journal's: the pieces written whole, the whole file's state then */
    NetSha256 jwhole;
    double jt, t0;
    uint8_t *cd_mem;            /* the directory's bytes, received first (its rules checked on them) */
    uint64_t cd_len, cd_got;
    int cd_checked;
    uint8_t *fifo;              /* the stream's other bytes, waiting for their turn in the file's order */
    uint64_t fifo_r, fifo_w;
    uint32_t *want;             /* the pieces the stream brings, in its order */
    uint32_t want_n, want_k;
    uint64_t want_off;
    /* the writer thread's (arc_work): busy with it, done (the whole file's SHA-256 then), what went wrong */
    volatile int wbusy, wdone;
    uint8_t wsha[32];
    char werr[160];
    /* protocol 22 (docs/MULTIPLAYER.md, "Same name, other content"): not sent whole and another of its name here: its
       directory (dirlen bytes: asked, or read again from the cache), its table, the keys of this machine's members the
       session keeps (modfs.h's view), the copies of the server's members it lacks or has otherwise (the parts) */
    int diff;
    uint32_t dirlen;
    uint8_t *dir;
    size_t dir_got;
    DirTab tab;
    uint64_t *keep;
    int nkeep;
    uint64_t keep_sum;
    char (*part)[MODFS_SESSION_PATH];
    int nparts;
} CArc;
#define ARC_FIFO (32u << 20)
enum { CA_NONE = 0, CA_MAP = 1, CA_DIGEST = 2, CA_PLANNED = 3, CA_GET = 4, CA_DONE = 5, CA_REFUSED = 6 };

typedef struct NetDlClient {
    int state;
    char root[PATH_CAP], own[PATH_CAP], server[96];
    int served, asked;
    NetDlSend send;
    double t0;
    int total, offers;
    CItem it[NET_DL_IDS];        /* the items, then (protocol 22) the parts of archives' members from NET_DL_CHUNK0 */
    int chunks;
    int box_ready;
    NetDlBox box;
    /* the download: the current item and file (the file's bytes on the way so far, their check), the replay's own
       file */
    int cur, cur_k, fd, file_on;
    uint64_t off;
    NetWire wire;
    char tmp[PATH_CAP];
    ZipW zip;
    char zip_tmp[PATH_CAP], zip_final[PATH_CAP];
    uint64_t done_bytes, all_bytes;
    double last_t, get_t0;
    int replay_asked, replay_got, box_mods;
    /* protocol 21: why this machine cannot join (netdl_client_refusal: the first reason, in the player's language),
       client_want's pass made, the verdict made once the files are settled */
    char refusal[160];
    int want_done, verdict;
    /* the item's journal (Mods/Downloading/<item>.<key>.done: the count of its files checked and kept in its .part) */
    char done_path[PATH_CAP];
    /* a download that stopped going on: its file begun, the bytes already in the .part checked again before the stream
       asks for the rest (refeed_left), once a member at most begun again from its start (retried) */
    int refeed_fd, resumed_k, retried;
    uint64_t refeed_at, refeed_left, member_at;
    /* the stream of the item being downloaded (netflow.h) */
    NetDlRaw raw;
    NetFlowRx rx;
    uint16_t stream, streams;
    int racing;
    /* the archives the offer names (sent whole), the stream's kind (NET_GET_FILES an item's, NET_GET_MAP or NET_GET_PIECES
       the archive sarc's) */
    CArc arc[NET_DL_ARCS];
    int arcs_total, arcs_got, offers_done, acur, smode, sarc;
    /* the writer thread: an archive written in its file's order between the frames (its pieces hashed, written, its
       whole file's SHA-256), under wlock for the FIFO's ends and its flags */
    ThreadMutex wlock;
    Thread writer;
    volatile int wrun, wthreaded, wcur;
    /* the index of this machine's archives (the author's request: never send what the client has): every zip of its
       Mods folder, by the indexer thread once the maps of the archives to download are here (idx_start): its map from
       the cache of the maps when one was made, else the pieces of its members whose compressed size is one of the
       server's members' (isize: a member of another size gives one of their pieces only when it grew at its end; an
       archive of 47 GiB is not read through for that, the stall); a piece of any of them with the same count and
       SHA-256 is taken from it. ilisted, imapped: the zips listed and those done (the waiting line's count) */
    Thread indexer;
    volatile int irun, ithreaded, idone, ilisted, imapped;
    int istarted, idx_n, idx_cached, idx_said;
    double idx_t0;
    uint64_t *isize;
    int isize_n;
    struct CIdx {
        NetArcMap map;
        int fd;                 /* the writer's handle on it, -1 none */
    } *idx;
    /* the speed for the box: the bytes the stream brought, measured every half second, smoothed */
    uint64_t flow_bytes, rate_mark;
    double rate_t, rate;
} NetDlClient;

/* netdl.c: the downloads' path and type rules */
extern int (*g_known)(int kind, const char *name);
extern int g_test_bad;
extern double g_test_free;
const char *ext_of(const char *path);
int path_check(const char *in, char *out, size_t cap, char *why, size_t wcap, int wide);
extern NetDlLog g_netdl_log;
void netdl_say(const char *fmt, ...);
void base_of(const char *path, char *out, size_t cap);

/* netdl_host.c: the downloads' server */
void dirtab_free(DirTab *t);
int dir_table(const uint8_t *blob, size_t len, uint64_t size, const char *name, DirTab *t, char *why, size_t wcap);

/* netdl_client.c: the downloads' client */
extern NetDlClient C;
extern int g_added;
void citem_free(CItem *c);
int client_send(const NetFiles *f);
void client_refuse(const char *english, ...);
void item_copy_rel(const CItem *c, char *out, size_t cap);
void client_stop_stream(void);
void client_ack(double now);
int view_of_file(const char *file, int own_only);
void view_names(int v, char *name, size_t ncap, char *file, size_t fcap);
int view_dir(int v, uint64_t *size, uint8_t cdsha[32], const uint8_t **dir, size_t *dir_n);
int view_parts(int v, char (*files)[PATH_CAP], int cap);

/* netdl_archives.c: the archives a client fetches */
int arc_name_ok(const char *n);
void arc_free(CArc *a);
void arc_refuse(CArc *a, const char *why);
void arc_journal_write(CArc *a);
void arc_plan(CArc *a);
int arc_maps_next(void);
void diff_pump(void);
int arcs_pending(void);
int maps_here(void);
void idx_start(double now);
void writer_main(void *arg);
int arc_data(CArc *a, const NetFlowSlot *s, const uint8_t *b);
int arc_advance(double now, uint64_t budget);
