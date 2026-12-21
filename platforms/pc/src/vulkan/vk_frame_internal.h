/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/*
 * What the files of the Vulkan renderer's frames share (docs/PORTING_PC.md "Rendering (step C)"): the state of the
 * frames, the render targets, the buffers and the draws, and the functions one file calls in another.
 *   vk_frame.c              the frames: command buffers, submissions, the GPU's timestamps, the start and the end, a
 *                           device lost and made again, the memory's counts, and gfx.h's table of functions;
 *   vk_frame_record.c       a pass's commands kept in a list and recorded by several threads;
 *   vk_frame_targets.c      the screen, the render targets, the passes, the views, the world's part (~Tone Mapping);
 *   vk_frame_draw.c         the interface's states, the buffers, the programs' parameters and the draws;
 *   vk_frame_checkpoints.c  the diagnostic option Checkpoints;
 *   vk_frame_shadows.c      the port's sun shadows (the cascades) and the cars' cover maps;
 *   vk_frame_copies.c       the copies of the screen and of the targets the programs read, the read-back;
 *   vk_frame_prepass.c      the main view's depth prepass, its probe and the ambient occlusion;
 *   vk_frame_rain.c         the port's rain drawn on the cars.
 */

#include "vk_int.h"

#include "common.h"
#include "display.h"
#include "glview.h"
#include "hlsl.h"
#include "jobs.h"
#include "plat.h"
#include "port.h"
#include "shaders.h"

#include "../platform/pc.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- render targets (index 0: the screen) ---- */

enum { TARGETS_MAX = 512 };

typedef struct Target {
    int used, w, h;
    int pending;     /* made by the models' load thread, not cleared nor in the table yet (vk_target_load_finish) */
    int has_depth;   /* made with a depth buffer (kept to make it again after a loss) */
    VkImage color, depth;
    VkImageView cview, dview;
    VkAlloc cmem, dmem;
    unsigned tex;
    VkImageLayout clayout;
    int depth_ready; /* its depth has been written once (cleared at creation) */
    int samples;     /* 1, or the screen's MSAA */
    VkImage resolve; /* the screen multisampled: its single-sample picture, resolved at the frame's end */
    VkAlloc rmem;
    int fmt;         /* its colour (vk_int.h VK_COLOR_*): the screen's picture in place, a render target's own */
    VkImageView rview; /* the resolved picture's view (the world's HDR picture's: the curve's pass reads it), 0 none */
    VkImageLayout rlayout;
    unsigned ptex;   /* the HDR picture as the curve's pass reads it, in the table (its one-sample image), 0 none */
    /* The screen with ~Tone Mapping (vkg_world, vk_tone.c): its other picture, parked while this one is in place (the
       world's HDR picture while the interface draws; the interface's RGBA8 picture while the world draws), swapped in
       whole by pic_swap: everything that draws, copies or reads "the screen" reads the picture in place. */
    struct TargetPic {
        VkImage color, resolve;
        VkImageView cview, rview;
        VkAlloc cmem, rmem;
        VkImageLayout clayout, rlayout;
        int fmt;
        unsigned ptex;
    } alt;
} Target;

extern Target vk_targets[TARGETS_MAX];

/* ---- buffers ---- */

typedef struct Buf {
    int used;
    VkAlloc a;          /* its own storage */
    const void *block;  /* or a block the CPU writes (gfx_buf_block) */
    /* its data kept on the CPU (as the game's engine keeps the geometry it fills its buffers from again after a Reset,
       spec_finitions_pc 6.3): the buffer made again after a loss of the device */
    void *cpu;
    size_t cpu_bytes;
    int stored;         /* it holds data (cpu_bytes of it, cpu 0: allocated without data) */
    int nocopy;         /* its owner keeps its bytes (gfx_buf_drop_copy): no copy; after a loss, empty until filled */
    int pending;        /* filled by the models' load thread, its storage not made yet (vk_load.c) */
    int ahead;          /* its storage made by the load thread (ahead_a), its bytes in `stage` (vk_buf_load_finish) */
    VkAlloc ahead_a, stage;
} Buf;

/* The buffers, by their handle - 1, in pieces that never move (the models' load thread makes buffers while the frames
   read them: vk_load.c); vk_buffer_count the handles given so far. */
enum { VK_BUF_PIECE = 4096, VK_BUF_PIECES = 2048 };
extern Buf *vk_buf_pieces[VK_BUF_PIECES];
extern int vk_buffer_count;
extern unsigned *vk_free_buffers;
extern int vk_free_buffer_count, vk_free_buffer_cap;

static inline Buf *vk_buf_at(int k) {
    return &vk_buf_pieces[k / VK_BUF_PIECE][k % VK_BUF_PIECE];
}

/* Blocks the CPU writes: the pointer given out and its storage. */
typedef struct Block {
    void *ptr;
    VkAlloc a;
} Block;
extern Block *vk_blocks;
extern int vk_block_count, vk_block_cap;

/* ---- frames ---- */

enum { RC_SEC_MAX = 512 }; /* secondary command buffers a thread records in a frame, at most */
/* The timestamps of a frame's slot (the GPU's time of "prof vk:" and of the "perf" lines, gfx_gpu_take): its start, its
   end, then, on a frame of the zones' sample, one where the zone of its commands changes (gfx_gpu_zone), TS_MARKS at
   most. A frame of the sample comes TS_ZONE_US at least after the one before: a mark waits for the work before it
   (ALL_COMMANDS), measured at 0.1 to 0.2 ms of a GPU-bound frame at several hundred frames a second when every frame
   had its marks. */
enum { TS_MARKS = 126, TS_SLOT = 2 + TS_MARKS, TS_ZONE_US = 250000 };

typedef struct ThreadCtx {
    VkCommandPool pool;
    VkCommandBuffer cbs[64];
    int n, used;
    VkCommandBuffer sec[RC_SEC_MAX]; /* the passes' pieces this thread records (rc_record) */
    int nsec, usedsec;
} ThreadCtx;

/* The frames: the one being recorded and its slot, the command buffers and their pools per thread, the fences and
   semaphores, the GPU's timestamps, the pass in progress, a capture asked, a device lost. */
typedef struct VkFrameState {
    int ready;
    int open;
    unsigned frame;
    int slot;
    ThreadCtx ctx[VK_FRAMES][VK_THREADS_MAX];
    int threads;
    VkCommandBuffer upload, draw;
    VkFence fence[VK_FRAMES], flush_fence;
    VkSemaphore acquired[VK_FRAMES];
    int submitted[VK_FRAMES];
    unsigned presented; /* the last frame presented, + 1 (0: none yet) */
    VkQueryPool qp;
    int ts[VK_FRAMES];
    double ts_period;
    int zone;                                    /* the zone of the commands being recorded (gfx_gpu_zone) */
    int ts_n[VK_FRAMES];                         /* the slot's marks */
    int ts_zoned[VK_FRAMES];                     /* the slot's frame is of the zones' sample */
    uint64_t ts_zone_at;                         /* when the sample's last frame opened (us) */
    uint8_t ts_zone0[VK_FRAMES];                 /* the zone at the slot's start */
    uint8_t ts_zone[VK_FRAMES][TS_MARKS];        /* the zone from each mark on */
    unsigned ts_full;                            /* frames whose marks ran out (the last zone kept to their end) */
    int zone_every;                              /* the test option ZoneEveryFrame: every frame of the zones' sample */
    int ts_probe[VK_FRAMES];                     /* the slot's frame has the probe of the shadows' reading (PROBE) */
    GfxGpuTimes gpu;                             /* the "perf" lines' totals since gfx_gpu_take */
    int rendering, cur, clear_next;
    uint64_t t_open;
    unsigned surface_n; /* the surface's change number the screen was made at */
    char report[400];
    int capture_wait;
    char capture_name[96];
    /* the device lost: dropped (everything let go of, nothing made again yet), the next try (ms, plat_tick_ms) */
    int dropped;
    uint64_t retry_at;
    int remake_refused; /* the blocks the CPU writes cannot outlive the device: it is not made again */
} VkFrameState;
extern VkFrameState vk_frame;

/* The OpenGL-like state of the interface. */
typedef struct VkInterfaceState {
    int vp[4];
    int sc_on, sc[4];
    GfxState st;
    int front_ccw;
    int front_flip; /* gfx_front_flip */
    int depth_far;  /* gfx_depth_far: the viewport's depth range held at the far plane */
    /* the basic program */
    unsigned arrays;
    int stride, pos_dims;
    size_t pos_off;
    long nrm_off, uv_off;
    const float *cl_xyz, *cl_uv;
    int client;
    int tex_on, lighting, alpha_func;
    float color[4], alpha_ref, light_eye[3], ambient[3], light_col[3];
    int fog_mode;
    float fog[3], fog_col[3];
    float mv[16], proj[16];
    int bdirty;
    unsigned bepoch;
    VkDeviceAddress baddr;
    /* bindings */
    unsigned vbuf, ibuf;
    GfxProg *prog;
    unsigned unit[8];
    float bias[8]; /* the level bias of each unit's texture (unit 0: the basic program's too) */
    uint8_t addr[8]; /* each unit's addressing (gfx.h GFX_ADDR_SET ...; 0 its texture's own) */
} VkInterfaceState;
extern VkInterfaceState vk_state;

/* The world's part of the frame (~Tone Mapping: gfx_world, vk_tone.c): while on, the screen's draws go to its HDR
   picture; the rectangle it covered is brought to the interface's picture by the curve (world_pass) before the next
   draw of the interface, a read-back or the frame's end. */
typedef struct VkWorldPart {
    int on;      /* the HDR picture in place on the screen (vk_targets[0]) */
    int pending; /* drawn since the curve's last pass: the pass is owed */
    int clear;   /* the HDR picture not yet drawn this frame: cleared at its first pass */
    int mode;    /* the pending part's: 1 its views own the rectangle, 2 drawn over the page (gfx.h gfx_world) */
    int page;    /* the page brought into the HDR picture under it (vk_tone_import) */
    int has, x0, y0, x1, y1; /* the rectangle the world covers (Vulkan's, from the top) */
    unsigned passes, failed;
} VkWorldPart;
extern VkWorldPart vk_world;

/* What the command buffer has been given, so that each draw sets only what changed. */
typedef struct VkCmdState {
    VkPipeline pipe;
    VkPipelineLayout layout;
    int set_bound;
    VkViewport vp;
    VkRect2D sc;
    int vp_set, sc_set;
    int cull, front, dtest, dwrite, dfunc, bias_on, bias;
    VkBuffer vb, ib;
    VkDeviceSize vb_off, ib_off, vb_stride;
    VkDescriptorSet mod_set;
} VkCmdState;
extern VkCmdState vk_cmd;

/* The wet look's probe (vk_frame.c, the views' block points to it: vk_frame_shadows.c). */
#define WETP_US 2000000u
#define WETP_POINTS 4096
typedef struct VkWetProbe {
    uint64_t at;                              /* when the last probe was laid (us) */
    const volatile uint32_t *map[VK_FRAMES];  /* the words of the probe of the frame recorded in the slot, 0 none */
    int points[VK_FRAMES];
    VkDeviceAddress addr;                     /* this frame's (its views share them), 0 none */
    uint32_t shift, cols;
    unsigned frame;
    GfxWetStats acc;
    uint32_t *copy;                           /* the words read out */
} VkWetProbe;
extern VkWetProbe vk_wet_probe;

/* ---- a pass's commands recorded by several threads (vk_frame_record.c) ---- */

enum { RC_PIPE, RC_SET, RC_VP, RC_SC, RC_CULL, RC_FRONT, RC_DTEST, RC_DWRITE, RC_DFUNC, RC_BIASON, RC_BIAS, RC_VB, RC_IB, RC_PUSH, RC_DRAW,
       RC_DRAWI, RC_CLEAR, RC_CHECK, RC_TS };

/* The diagnostic option Checkpoints: what a mark stands for (checkpoint, below). */
enum { CK_RING = 16384, CK_DRAW = 0, CK_CASCADE, CK_2D, CK_COPY, CK_DEPTH_COPY, CK_FRAME_END, CK_MOD };

typedef struct RcSet {
    VkPipelineLayout layout;
    VkDescriptorSet set, set1; /* set1: a mod's set 1, the bindless table (~Mod Shader Shadows), 0 none */
    uint32_t n, offs[4];
} RcSet;
typedef struct RcBuf {
    VkBuffer buf;
    VkDeviceSize off, stride;
} RcBuf;
typedef struct RcPush {
    VkPipelineLayout layout;
    VkPush pc;
} RcPush;
typedef struct RcDraw {
    uint32_t count, first;
} RcDraw;
typedef struct RcClear {
    uint32_t n;
    VkClearAttachment a[2];
    VkClearRect r;
} RcClear;

/* What the pass has set so far (where a piece starts); -1 or 0: not set. */
typedef struct RcState {
    VkPipeline pipe;
    RcSet set;
    VkViewport vp;
    VkRect2D sc;
    int vp_set, sc_set, cull, front, dtest, dwrite, dfunc, bias_on, bias_set;
    float bias;
    RcBuf vb, ib;
} RcState;

typedef struct RcChunk {
    RcState start;
    uint8_t *buf; /* the commands: a type and a size (4 bytes each), the arguments (8-byte steps) */
    size_t n, cap;
    int draws, slot, depth, stencil, samples, fmt;
    VkCommandBuffer cb; /* the secondary it was recorded into */
} RcChunk;

/* The recording of a pass's list by several threads: the workers, the pieces and their secondaries, the counts. */
typedef struct VkRecord {
    Jobs *jobs;
    int workers, chunk_draws;
    int defer;          /* this pass's commands go to the list */
    int target, clear;  /* the pass's target and its clears at the start (begin_rendering) */
    RcState cur;
    RcChunk **chunk;    /* the pieces (made once, kept with their buffers) */
    int nchunk, capchunk, used;
    int given, busy;    /* pieces of this pass given to the workers; some not yet waited for */
    unsigned seq;       /* pieces given this frame (the worker of each: seq modulo the workers) */
    int want;           /* the test command "recthreads N": the workers used from the next frame (-1 none asked) */
    uint64_t acc_us, acc_wait; /* since the last "recthreads": the main thread's recording, its waits, frames, pieces */
    unsigned acc_frames, acc_chunks;
    /* which passes are cut: the n-th pass of a frame is when the n-th pass of the frame before drew twice a piece or more
       (a small pass, an interface's or a gauge's, costs more as a list than straight) */
    int ord;
    unsigned ord_draws0, ndraws;
    unsigned prev_draws[64], this_draws[64];
    int lane_given[VK_THREADS_MAX];
    VkCommandBuffer *cbs;
    int capcbs;
} VkRecord;
extern VkRecord vk_record;

/* ---- the diagnostic option Checkpoints (vk_frame_checkpoints.c) ---- */

typedef struct CkMark {
    unsigned frame;
    uint16_t pass, target, prog;
    uint8_t kind, mod, skin, sky, proj, shadow, light;
    int id;
    VkPush pc;
    /* the common code's label (gfx_mark): the object, its car (gfx.h's value + 3: 0 never labelled); the session's
       clock of the frame (gfx_mark_clock) */
    char what[24];
    int car;
    float clock;
    /* the places of the table the draw reads (its push block's maps, its views' block's: the clouds' map, the last
       frame's copies, the water's maps): their writes' count at the draw (gen), compared at the submission and once
       done; badmap: a word that named a place without a texture of its kind, or a sampler not made, at the draw */
    int8_t cube_unit;
    uint8_t badmap, mod_cube; /* mod_cube: a mod's draw, the units of its set that hold a cube map */
    uint8_t nview;            /* the views' block's words it reads (view[], as written there) */
    uint32_t view[8];
    uint32_t gen;
} CkMark;
/* The marks of the option Checkpoints: the ring of what they stand for and each slot's first and last. */
typedef struct VkCheckpoints {
    CkMark *ring;
    uint64_t seq;
    char what[24];
    int car;
    float clock;
    /* each slot's last frame: its first and last marks (the addresses it pushed checked again once its fence is
       waited), the counts of the checks */
    uint64_t first[VK_FRAMES], last[VK_FRAMES];
    unsigned frame[VK_FRAMES];
    uint64_t checked, bad;
} VkCheckpoints;
extern VkCheckpoints vk_checkpoints;

/* ---- the port's dynamic sun shadows (vk_frame_shadows.c) ---- */

/* The sun's cascades (vk_frame_shadows.c's description): their image and views, the pass in progress, the views'
   block and the block of no shadow. */
typedef struct VkSunShadows {
    int side, n;                                     /* asked (kept through a device made again) */
    VkImage image;
    VkAlloc mem;
    VkImageView array_view, layer_view[GFX_SUN_CASCADES];
    VkImageLayout layout[GFX_SUN_CASCADES];
    int held[GFX_SUN_CASCADES];                      /* the layer holds what its last pass drew (its pass may keep it) */
    int pass;                                        /* the cascade being drawn + 1, 0 none */
    int saved_cur;
    VkDeviceAddress fp;                              /* the cascade's frame block (its projection) */
    VkDeviceAddress addr, off_addr;                  /* the views' block, the block of no shadow */
    unsigned epoch, off_epoch;
    const void *map, *off_map;                       /* their bytes as written (~Ambient Occlusion's copies, ao_block) */
    unsigned draws, passes;
    int zone_was;                                    /* the zone before a cascade's or a cover map's pass (gfx_gpu_zone) */
    GfxSunShadow cpu;                                /* the views' block as given, for the mods' shaders (~Mod Shader
                                                        Shadows), and its count of changes; cpu_on 0: none */
    int cpu_on;
    unsigned cpu_epoch;
    /* the diagnostic option Checkpoints: the texture words the views' block at addr has the programs read (the clouds'
       map, the last frame's copies, the water's maps), as written there: a draw's marks take them without reading the
       arena (the GPU's memory, slow for the CPU to read) */
    uint32_t words[14];
    int nwords;
    /* ~Directional Light (game/gfx.h GfxSceneLight): every view's, in every block (the block of no shadow too): dl
       (on, the sun's factor) and dc[6] (the sky's cube) at 1520; its count of changes (the block of no shadow made
       again) */
    float light[28];
    unsigned light_serial, off_light;
} VkSunShadows;
extern VkSunShadows vk_sun;

/* The views' block (SunP of vk_prog.c): its bytes (the wet look's probe's address and word at 1504 and 1512, the
   directional light's at 1520, the ambient occlusion's word at 1632, the wet ground's own view at 1648, ~Spot Lights'
   words' address, square's side and records' first word at 1744, the eye from its corner at 1760). It and the mods'
   rows (vk_sun_rows) hold five cascades. */
#define SUN_BLOCK 1776
#define SUN_LIGHT_AT 380
#define SUN_AO_AT 408
#define SUN_SPOT_AT 436
_Static_assert(GFX_SUN_CASCADES == 5, "the views' block and the mods' rows hold five cascades");

/* ---- the copies the programs read (vk_frame_copies.c) ---- */

/* The screen's depth copy (gfx_screen_depth_copy: ~Wet Reflections). */
typedef struct VkDepthCopy {
    VkImage image;
    VkImageView view, att;
    VkAlloc mem;
    unsigned tex;
    int w, h;
    VkImageLayout layout;
} VkDepthCopy;
extern VkDepthCopy vk_depth_copy;

typedef struct VkCopyImage {
    VkImage image;
    VkImageView view;
    VkAlloc mem;
    unsigned tex;
    int w, h, fmt; /* fmt: the picture it copies (the world's HDR one with ~Tone Mapping) */
    VkImageLayout layout;
} VkCopyImage;
extern VkCopyImage vk_screen_copy, vk_glass_copy, vk_target_copy;

/* The read-back's buffer: in the system's cached memory, kept from one read to the next (the frame's arena may be the
   GPU's own memory seen through the bus, which the CPU reads very slowly: a 4K picture took about a second). */
typedef struct VkReadback {
    VkBuffer buffer;
    VkDeviceMemory memory;
    uint8_t *map;
    VkDeviceSize size;
    int coherent;
} VkReadback;
extern VkReadback vk_readback;

/* ---- the main view's depth prepass and the ambient occlusion (vk_frame_prepass.c) ---- */

/* The main view's depth prepass (vk_frame_prepass.c's description): its list, its image, its counts. */
typedef struct VkPrepass {
    int on;             /* the option */
    int armed;          /* the pass being recorded has a prepass */
    int stopped;        /* a blended draw wrote the depth: nothing more into the prepass */
    int barrier;        /* a depth clear after the stop, or a draw writing the depth with another function: no skip */
    int used, draws;    /* draws that took the skipping block, draws of the prepass */
    int draw_in;        /* the draw being prepared goes into the prepass (pipe, pc) */
    VkPipeline pipe;
    VkPush pc;
    RcState start;      /* the pass's state when the prepass began */
    uint8_t *buf;       /* its commands (rc_play's format) */
    size_t n, cap;
    VkImage image;
    VkImageView view, att; /* the depth's view (read), both aspects' (drawn) */
    VkAlloc mem;
    unsigned tex;
    int w, h;
    VkImageLayout layout;
    VkDeviceAddress addr; /* the views' block with the prepass's word, this frame (0 none) */
    const void *map;      /* its bytes as written */
    unsigned epoch;
    VkDeviceAddress probe_sh; /* the views' block of the pass's view, for the probe (its epoch: probe_epoch) */
    unsigned probe_epoch;
    uint64_t frames, runs, sum_draws, skips_draws, all_draws, stops; /* the "prof vk" line's counts */
} VkPrepass;
extern VkPrepass vk_prepass;

/* ~Ambient Occlusion: its two pictures, the view's frustum and rectangle, the views' blocks with its word. */
typedef struct VkAmbientOcclusion {
    int armed;
    float frustum[6]; /* the view's (gfx_view_3d): left, right, bottom, top, near, far */
    float rect[4];    /* its rectangle on the screen: x, y from the top, width, height (pixels) */
    VkImage image[2];
    VkImageView view[2];
    VkAlloc mem[2];
    unsigned tex[2];
    VkImageLayout layout[2];
    int w, h;    /* the screen's: the blur's picture (tex[1]) */
    int div;     /* the measure's picture (tex[0]): the screen's divided by this on each side (~Ambient Occlusion
                    Half) */
    VkDeviceAddress src[4], dst[4]; /* the views' blocks and their copies with the word, this epoch */
    unsigned epoch;
    int n;
    uint64_t passes;
} VkAmbientOcclusion;
extern VkAmbientOcclusion vk_ambient_occlusion;

/* ---- the port's rain on the cars (vk_frame_rain.c) ---- */

/* The car being drawn in the rain (gfx_rain_car) and its part's block. */
typedef struct VkRainCar {
    VkDeviceAddress car;   /* the car's block (0: none) */
    VkDeviceAddress d;     /* the part's block (0: none: the part drawn as the game draws it) */
    uint32_t *dmap;        /* its words (the glass's added to them: vkg_rain_glass_part), in the card's memory: written,
                              never read (uncached for the processor) */
    uint32_t words[12];    /* the same words as written there, read in their place (rain_part_word) */
    unsigned epoch;        /* the arena's frame they belong to */
    uint32_t maps[4];      /* the tiled maps' words for the car's block (GfxRainCar.tx) */
    float g[4];            /* ~Rain Windscreen: the car's block's g and gx (vk_glass.c) */
    uint32_t gx[4];
    int wet;               /* the car holds water or the rain falls on it (its mean, I or a cell of its map): the rain
                              drawn over its parts whose programs do not read it (vk_rain_over) */
    int cover_uv;          /* the part's base map's uv pair (vkg_rain_part_cover), -1 none */
} VkRainCar;
extern VkRainCar vk_rain_car;

/* ~Rain Windscreen: the water owed over the glass's draw just prepared (vk_frame_rain.c's description). */
typedef struct VkGlassOver {
    int on;                 /* the draw just prepared is a glass's: its water owed after it */
    VkPipeKey key;
    VkPush pc;
    VkDeviceAddress fp;     /* the last game program's frame block, of the pass fp_cur in the arena's frame fp_epoch */
    unsigned fp_epoch;
    int fp_cur;
    uint64_t draws;
} VkGlassOver;
extern VkGlassOver vk_glass_over;

/* ~Rain Car Wetness drawn over a part whose program does not read it (vk_frame_rain.c's description). */
typedef struct VkRainOver {
    int on;
    VkPipeKey key;
    VkPush pc;
    uint64_t draws, armed;
} VkRainOver;
extern VkRainOver vk_rain_over;

/* The draws that read indices past their buffer, left out (vk_frame_draw.c; the "prof vk" line). */
extern unsigned vk_index_past;

/* ---- the functions one file of the family calls in another ---- */

/* The renderer's side of gfx.h (gfx_pc.h GFX_BACKEND_API), one vkg_ function for each entry, defined across the
   family; vk_frame.c gathers them into gfx_vk_backend. */
#define GFX_ENTRY(ret, name, params, args) ret vkg_##name params;
GFX_BACKEND_API(GFX_ENTRY)
#undef GFX_ENTRY

/* vk_frame.c: the frames: barriers, command buffers, submissions, the GPU's timestamps */
VkImageAspectFlags depth_aspect(void);
int depth_has_stencil(void);
VkCommandBuffer cmd_draw(void);
void flush_now(void);
int vkg_gpu_zone(int zone);
VkImage screen_final(VkCommandBuffer cb);

/* vk_frame_record.c: a pass's commands recorded by several threads */
void rc_state_reset(RcState *s);
void rc_prologue(VkCommandBuffer cb, const RcState *s);
void rc_play(VkCommandBuffer cb, const uint8_t *b, size_t n);
void rc_chunk_new(void);
void rc_cmd(int type, const void *p, size_t size);
void rc_abandon(void);
void rc_setup(void);
void rc_pass_end(void);

/* vk_frame_targets.c: the screen, the render targets, the passes and the views */
int vk_image_make(int w, int h, VkFormat fmt, VkImageUsageFlags usage, VkImageAspectFlags aspect, int samples,
                  VkImage *image, VkImageView *view, VkAlloc *mem, const char *name);
void target_images_free(Target *t);
void pic_swap(Target *t);
void target_destroy_now(Target *t);
int screen_make(int w, int h);
void screen_follow_surface(void);
void map_rect(int x, int y, int w, int h, float out[4]);
void rendering_end(void);
void rendering_begin(void);
void begin_rendering(VkCommandBuffer cb, int target, int clear, VkRenderingFlags flags);
int target_images_make(Target *t);
void page_free(int now);
void world_pass(void);
void world_finish(void);
VkRect2D scissor_rect(void);

/* vk_frame_draw.c: the states, the buffers and the draws */
void cmd_forget(void);
int buf_upload(Buf *b, size_t bytes, const void *data);
/* A buffer's storage and staging made by the load thread, let go of with the device. */
void buf_ahead_drop(Buf *b);
int buf_storage(unsigned id, VkBuffer *buf, VkDeviceSize *off);
uint32_t tex_word(unsigned tex, int cube, float bias);
void push_block(const VkPush *pc);
void bind_vertices(VkBuffer buf, VkDeviceSize off, VkDeviceSize stride);
int bind_pipeline(const VkPipeKey *key, VkPipelineLayout layout);
void key_attr(VkPipeKey *k, int loc, int fmt, size_t off);
int basic_vertices(VkPipeKey *k, int count, VkBuffer *buf, VkDeviceSize *off, VkDeviceSize *stride);

/* vk_frame_checkpoints.c: the diagnostic option Checkpoints */
void checkpoints_slot(int opening, int slot);
void checkpoint(int kind, unsigned prog, const GfxProg *p, const VkPush *pc, VkCommandBuffer direct);

/* vk_frame_shadows.c: the sun's cascades and the cars' cover maps */
void sun_images_free(void);
int sun_images(void);
void cover_free(int now);
VkDeviceAddress sun_block(void);
int sun_draw_prepare(int vcount);

/* vk_frame_copies.c: the copies and the read-back */
void copies_drop(void);
unsigned vkg_screen_depth_copy(void);
void readback_free(void);

/* vk_frame_prepass.c: the depth prepass and the ambient occlusion */
void pre_mirror(int type, const void *p, size_t size);
void pre_free(int now);
int pre_wanted(void);
void probe_free_images(int now);
void pre_arm(void);
void ao_free(int now);
void ao_arm(const GfxView3D *v);
VkDeviceAddress ao_block(VkDeviceAddress sh);
void pre_pass(void);
int pre_skip_ok(void);
void pre_draw(const GfxProg *p, const VkPipeKey *key, const VkPush *pc);
void prepare_in_pictures(VkPipeKey *k);

/* vk_frame_rain.c: the rain on the cars */
void glass_over_arm(const VkPipeKey *key, const float *mv, VkDeviceAddress fp);
void glass_over_mod_arm(const VkPipeKey *key, const float *mv, VkDeviceAddress fp);
void glass_over_draw(int type, const RcDraw *d);
void glass_over_prepare(void);
void rain_over_prepare(const GfxProg *p, const GfxLayout *l, int blend, int dst);
void rain_over_arm(const VkPipeKey *key, const GfxProg *p, const float *mv, VkDeviceAddress fp);
void rain_over_draw(int type, const RcDraw *d);
