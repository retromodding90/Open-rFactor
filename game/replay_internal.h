/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the replays share and nothing else reads (replay.h is the rest of the game's view): the samples,
   the streams, the recorder's and the player's state, and the functions one replay file calls in another. Included
   last by each of them. */
#pragma once

/* Behaviour notes: docs/specs/spec_replay.md (sections in the comments) and notes_replay.md (local notes) (A the
   50-byte car sample, B the car entry, C the header, D the studio block, E the letterbox). The game's routines it
   follows are listed in docs/specs/exe_map.md. */

#define RING 256          /* slices of the waiting buffer (3.6) */
#define ELEM_DATA 112     /* payload room of a buffered element (car sample 50, messages up to 100) */
#define SAMPLE_BYTES 50
#define REFS 320          /* waiting samples remembered per slot for the thinning */
#define THIN_WINDOW 12
#define ENTRY_CAP 512
#define OVERLAY_BIT 0x80000000u
#define OPEN_TIME (-1.0e32f)

enum { CLASS_STATE = 0, CLASS_VEHICLE = 1, CLASS_PORT = 7 };

/* ---------- the 50-byte car sample (notes A) ---------- */

typedef struct Sample {
    float t;
    float pos[3], rot[9], q[4], vel[3], spin[3], acc[3];
    float susp[4], wheel[4];
    float engine, throttle, steer;
    int brake, headlights, in_pits, gear, driver;
    unsigned parts;
} Sample;

/* ---------- streams: the working copy in memory or in _vcr<n>.tmp (4.8) ---------- */

typedef struct Stream {
    int open, mem;
    uint8_t *buf;
    size_t len, cap;
    FILE *f;
    char path[PATH_CAP];
    int reading;
    int spilled; /* a stream in memory that went on in its file (~Replay Memory Limit) */
    uint8_t *cache;
    size_t cache_off, cache_len;
} Stream;

#define CACHE_BYTES 65536

/* ---------- recorder ---------- */

typedef struct Elem {
    float t;
    uint32_t hdr;
    uint8_t dead, size;
    uint8_t data[ELEM_DATA];
} Elem;

typedef struct Slice {
    Elem *e;
    int n, cap;
} Slice;

typedef struct Ref {
    int seq, idx;
} Ref;

typedef struct FrameIx {
    float t;
    uint32_t off;
    uint32_t n;
} FrameIx;

typedef struct EntryRec {
    int slot;
    ReplayEntry e;
    float start, end;
} EntryRec;
/* The recorder's state. */
typedef struct Recorder {
    int on;
    ReplayStart st;
    char root[PATH_CAP], gdb[320], rfm[64], season[64], dir[PATH_CAP], scn[64], aiw[64];
    int fidelity, super_player, slots, record_replays, record_hotlaps;
    float interval, tol_pos, tol_ori;
    double last_pass, begin_clock, last_clock, last_ident;
    float slot_acc[REPLAY_SLOTS], ring_acc;
    Slice ring[RING];
    int first, next; /* sequence numbers of the slices held: [first, next) */
    int pass;
    float prev_vel[REPLAY_SLOTS][3], prev_q[REPLAY_SLOTS][4];
    double prev_t[REPLAY_SLOTS];
    unsigned char have_prev[REPLAY_SLOTS];
    float lock[REPLAY_SLOTS];
    Stream stream;
    FrameIx *fx;
    int fx_n, fx_cap;
    long items;
    double rec_start, rec_end;
    EntryRec *ent;
    int ent_n;
    float hot0, hot1;
    char last_save[160];
    uint64_t cost, cost_max; /* time in the passes since the last debug line, us */
    int cost_n;
} Recorder;
/* The "prof replay:" line's counts since the last line (port tool). */
typedef struct RecorderProf {
    uint64_t pass_us, pass_max, flush_us, flush_max, t0;
    unsigned passes, elems, flushes;
    size_t bytes;
} RecorderProf;

/* The last samples of each slot, decoded once for the thinning (a window is looked at again every 12 passes). */
#define DEC_CACHE 16
typedef struct DecCache {
    int seq[DEC_CACHE], idx[DEC_CACHE], next;
    Sample s[DEC_CACHE];
} DecCache;

/* A free object's state (spec_replay 10.2): class 0, sub-type its type, slot 255, the session in bits 24..26 and the
   object's replay state in 27..28; 24 bytes as the game packs them (every rounding the FPU's, to the nearest). */
#define OBJECT_BYTES 24

/* What the header of a .Vcr says (spec_replay 8.2, 8.3, 9.4). */
typedef struct VcrHead {
    char rfm[64], season[64], scn[64], aiw[64];
    int player_slot, session, flag, start_min;
    EntryRec *ent;
    int ent_n;
    uint8_t *studio; /* the studio's block */
    size_t studio_n;
} VcrHead;

/* One write of a .Vcr from a stream of frames: all of them, those of ]a ; b] (the hotlap), or those of the studio's
   windows with only the class 3 / sub-type 6 elements of the others. */
typedef struct VcrWrite {
    char path[PATH_CAP];
    int mode;           /* 0 plain, 4 gzip level 9 (the third word of the engine's header line) */
    int range;          /* 1: the frames of ]a ; b] */
    float a, b;         /* the header's start and end */
    float *win;         /* the studio's windows */
    int nwin;
    int rotate;         /* the session's set (4.1) afterwards: name, in dir */
    char name[160];
    char notice[32];    /* "Saving Replay", "Saving Hotlap" */
} VcrWrite;

typedef struct VcrJob {
    VcrHead h;
    Stream own;         /* the stream the job took over (a recording that ended, a replay left) */
    Stream *src;
    FrameIx *fx;
    int fx_n, own_fx;
    char dir[PATH_CAP];
    VcrWrite w[2];
    int nw;
    char note[320];
    char session_file[PATH_CAP]; /* the session's replay written (its name after the numbering), "" none */
} VcrJob;

/* ---------- reading (spec_replay 8, 9.4) ---------- */

typedef struct Reader {
    gzFile gz;      /* a file (plain or gzip) */
    Stream *s;      /* or a working stream */
    size_t off;
    int bad;
} Reader;

/* replay.c: the replays. */
void unpack_pos(const uint8_t *in, float p[3]);
void unpack_sample(const uint8_t *p, uint32_t hdr, float t, Sample *s);
void interp_sample(const Sample *a, const Sample *b, float t, Sample *o);
int stream_create(Stream *s, int mem, const char *dir);
void stream_write(Stream *s, const void *data, size_t n);
size_t stream_read(Stream *s, size_t off, void *out, size_t n);
void stream_free(Stream *s);
extern Recorder g;
extern Ref g_refs[REPLAY_SLOTS][REFS];
extern RecorderProf g_prof;
void flush_oldest(void);
extern DecCache *g_dec[REPLAY_SLOTS];
void drop_recording(void);
void pass(double clock);

/* replay_file.c: the. */
void job_reap(void);
void job_finish(void);
void head_free(VcrHead *h);
void head_studio(VcrHead *h);
void rotate(const char *dir, const char *name, int keep, const char *working, char *final_path, size_t cap);
void job_free(VcrJob *j);
void job_run(VcrJob *j);
void job_start(VcrJob *j);
extern void (*g_notice)(const char *text);
size_t recorder_held(void);
int read_header(Reader *r, ReplayFileInfo *o, VcrHead *keep, int studio_load);
