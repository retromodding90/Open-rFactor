/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the cockpit's displays share and nothing else reads (cockpit.h is the rest of the game's view):
   the faces, the sets of instruments, the gauges and the readouts, and the functions one cockpit file calls in
   another. Included last by each of them. */
#pragma once

enum { G_SPEED, G_TACH, G_WATER, G_OIL, G_OILPRESS, G_FUELPRESS, G_FUEL, G_COUNT };

/* The texture a gauge or a readout shows on its cockpit material. The game marks it a render target: each frame it
   copies the file's picture into it and the GPU draws the needles or the glyphs over it (spec_aiguilles). The port
   does the same only on request (gpufaces in vita3k.txt, glview_target_mode). By default, on the console as in the
   emulator, the CPU composes the picture, only where it changed, and writes that rectangle in place into one of three
   one-level textures shown in turn (one level as the game's targets, spec_aiguilles 1.1): the GPU may still read the
   two others (triple buffering), so neither a new texture, nor glGenerateMipmap, nor a wait for the GPU is needed.
   "facemips" in vita3k.txt keeps the former path (a new texture with its mips at each change, glview_single_level_mode
   2) for comparisons.
   Any cockpit display (gauge, readout, the LCD's pages) uses it the same way:
   - face_init(face, picture, w, h) once; face.tex is what its material samples (cockpit_texture);
   - GPU (face.gpu): face_open copies the picture back, then glview_draw_quad / glview_draw_sub draw over it with
     SRC_ALPHA / INV_SRC_ALPHA and the alpha test, face_close ends it; glview_target_bind(0, 0) once all are done;
   - CPU: face_restore puts the picture back over a rectangle of face.px, the caller paints there, face_changed
     notes that rectangle (several may follow), face_flush sends them; face_flush each frame also finishes a write
     that had to wait. */
#define FACE_RING 3
/* Rectangles (x0, y0, x1, y1) of a face: a change far from another (the two tyres of the LCD's page 3, two lines of
   the standings) stays its own rectangle; rectangles that touch are merged, all of them into one when the list is
   full. */
#define FACE_RECTS 8
typedef struct RectList {
    int n;
    int r[FACE_RECTS][4];
} RectList;
typedef struct Face {
    int w, h;
    int gpu;                 /* drawn into target by the GPU */
    GlTarget target;
    GlTex bg;                /* GPU: the file's picture */
    uint8_t *px;             /* CPU: the composed picture */
    GlTex ring[FACE_RING];   /* CPU: the textures written in turn */
    unsigned shown[FACE_RING]; /* frame each ring texture was last shown */
    int cur;
    RectList pend[FACE_RING]; /* rectangles each ring texture still lacks */
    int dirty;               /* a change waits for a free ring texture */
    int mipped;              /* "facemips" (or no room for three whole textures): a new texture with mips at each change */
    unsigned tex;            /* what the cockpit samples */
} Face;

/* CPU path of the needles (port): where a needle picture can colour a pixel, as boxes in its texture coordinates (u0,
   v0, u1, v1), each over a band of texel rows: together they hold every point whose bilinear footprint reaches a
   texel of non-zero alpha. n = 0: the picture is transparent everywhere and draws nothing. */
#define SHAPE_BANDS 24
typedef struct NeedleShape {
    int n;
    float box[SHAPE_BANDS][4];
} NeedleShape;

/* Pixels of a face, row by row: columns lo[y]..hi[y]-1 of rows y0..y1-1 (none where lo >= hi). safe: a needle's
   pixels that all sample its picture away from the edges (raster_needle's short path). */
typedef struct Spans {
    int y0, y1;
    int16_t *lo, *hi;
    int safe;
} Spans;

typedef struct Gauge {
    float range[4];      /* min, max, begin angle, end angle (degrees, 0 = 3 o'clock, 90 = up) */
    float needle[2];     /* needle quad scale of the needle texture's size */
    float center[2];     /* pivot, fraction of the background */
    int clockwise;
    float fit;           /* stored background pixels / source pixels */
    char background[64];
    char needle_map[64];
    char peak_map[64];
    uint8_t *bg_px, *nd_px, *pk_px;
    int bg_w, bg_h, nd_w, nd_h, pk_w, pk_h;
    GlTex nd, pk;        /* GPU: the needle and peak needle pictures */
    Face face;
    int bound;
    int rank;            /* the name that found the face: 0 Background, 1 and 2 the fallbacks */
    char tex_name[64];   /* the face's texture */
    int posted;          /* the face holds the needles at quad_n / quad_p */
    float quad_n[8], quad_p[8];
    /* value: this frame's; prev: the last update's, from min (v - min); peak: the highest prev, from min, -FLT_MAX
       until the first update (the peak takes the previous frame's value, so it starts at min and never goes under it,
       spec_aiguilles 3). */
    float value, prev, peak;
    /* CPU: the needles' shapes, the pixels each one covers on the face now (sn, sp), and room for the next ones and
       for the pixels redone (tn, tp, redo), bg_h rows each in span_mem; row_mem: two float rows of bg_h. */
    NeedleShape nd_shape, pk_shape;
    int16_t *span_mem;
    float *row_mem;
    Spans sn, sp, tn, tp, redo;
} Gauge;
#define G_RANKS 3

enum { LED_RPM = 32, LED_LF = LED_RPM, LED_PSY, LED_PSR, LED_SL, LED_FR, LED_FY, LED_FB, LED_COUNT };

/* Bitmap font: a grid of cells from character 32, row-major, each glyph as wide as its first marker pixel. */
typedef struct Font {
    uint8_t *px;
    int w, h;
    int cell_w, cell_h, cols, count;
    unsigned char advance[224];
} Font;

/* Digital readouts drawn over their background material at the pen origin, scaled; the LCD shows the MFD's pages. The
   background is a material name, compared whole (no extension taken off); the defaults name materials no installed car
   has (spec_lcd_tableau 1.1). From D_PORT on, the port's (~Full Cockpit Displays, cockpit_full.c): the fuel, and a
   second reading of the gear, the speed and the LCD's lap time for a second screen; no default, so that only a cockpit
   info that names its background has one. */
enum { D_GEARS, D_SPEED, D_PLACE, D_LAPS, D_LCD, D_FUEL, D_GEARS2, D_SPEED2, D_LAPTIME2, D_COUNT };
#define D_PORT D_FUEL

/* What a display draws over its background, in order, in the face's pixels as Direct3D 9 places them (a pixel is
   sampled at its integer coordinates, spec_aiguilles 7.2): glyph quads of its font, icons of the HUD's atlas, layers of
   the damage picture, flat rectangles blended, and the pit menu's frame drawn without blending. Two frames with the same
   list give the same picture: the list is the exact change test (a port choice; the game redraws every frame). */
enum { FI_GLYPH, FI_ATLAS, FI_DAMAGE, FI_RECT, FI_FRAME };
typedef struct FaceItem {
    unsigned char kind, layer;
    unsigned color; /* ARGB */
    float x0, y0, x1, y1;
    float u0, v0, u1, v1;
    unsigned serial; /* the damage picture's (it changes inside the same item) */
} FaceItem;
#define DMG_PICTURE_LAYER (HUD_ART_PICTURE - HUD_ART_DAMAGE)
#define LCD_ITEMS 768
#define READOUT_ITEMS 32

typedef struct Digital {
    char font_name[64];
    char background[64];
    float scale[2];
    float color[4];
    Font font;
    uint8_t *bg_px;
    int bg_w, bg_h;
    GlTex font_tex;      /* GPU: the font picture */
    Face face;
    int bound;
    int posted;
    FaceItem *items, *drawn; /* this frame's list, and the one the face shows */
    int (*ink)[4], (*ink_drawn)[4]; /* CPU: the pixels each item can change (item_ink), of both lists */
    int n_items, n_drawn, cap;
    unsigned serial;     /* hud_art_serial when the face was drawn (the atlas and damage art it used) */
} Digital;

/* Handles: the gauges by their face's name (1 + 3 gauge + rank: a material whose texture is the one a better name later
   found keeps the file's picture), then LEDs, then the mirror, then the digital readouts. */
#define H_GAUGE(i, r) (1 + (i) * G_RANKS + (r))
#define H_LED (1 + G_COUNT * G_RANKS)
#define H_MIRROR (H_LED + LED_COUNT)
#define H_DIGITAL (H_MIRROR + 1)

/* Frame (glview_frame_number + 1) each handle's material was last drawn; the cockpit camera's flag of this frame. */
#define H_ALL (H_DIGITAL + D_COUNT)

/* ~Full Cockpit Displays (port choice, cockpit_full.c; PORTING "Full cockpit displays (port choice)"): what a cockpit
   info names beyond the game's instruments, for screens made for another game. The words a screen shows (DisplayWords:
   the headings <prefix>FUEL, <prefix>SPEED..., before FW_HEADINGS, then the sessions' <prefix>PRACTICE...), the light
   of the rev limit (RPMLimitLight) and two rows of lamps lit along the revs (RPMBar, RPMLight), each lamp a material
   <prefix>NN: the two digits hold 100 names a row. Their handles follow the readouts'. */
enum { FW_FUEL, FW_SPEED, FW_LAPTIME, FW_GEAR, FW_PRACTICE, FW_QUALIFY, FW_WARMUP, FW_RACE, FW_COUNT };
#define FW_HEADINGS FW_PRACTICE
enum { LAMP_BAR, LAMP_LIGHT, LAMP_ROWS };
#define LAMP_NAMES 100
#define H_WORD H_ALL
#define H_LIMIT (H_WORD + FW_COUNT)
#define H_LAMP(row, k) (H_LIMIT + 1 + (row) * LAMP_NAMES + (k))
#define H_FULL_END H_LAMP(LAMP_ROWS, 0)

/* One row of lamps: lamp k (the number its name ends with) lights from range[0] + k (range[1] - range[0]) / count
   revs. */
typedef struct LampRow {
    char prefix[64];
    int count;
    float range[2];
} LampRow;

/* What a cockpit info gives the full displays: its rows of lamps, the words' and the limit light's materials, where the
   fuel readout's text stands in its picture (0 left, 1 centre, 2 right), what the game's last RPM LED would show this
   frame (the limit light shows it while the game's 32 are held off), and the materials bound (the log's report). */
typedef struct FullDisplays {
    LampRow row[LAMP_ROWS];
    char words[64];
    char limit[64];
    int fuel_align;
    int last_led;
    int lamps_bound, words_bound, limit_bound;
} FullDisplays;
/* Textures met while the car loads, with the target bit of the first material that loaded each (spec_aiguilles 1.1). */
#define TEX_SEEN 256

/* One set of instruments: a cockpit model's (the game: every vehicle loads its own cockpit info and instruments, in its
   vehgfx object; spec_lcd_tableau 11, spec_aiguilles 10). Set 0 is the player's car; an opponent model of another
   cockpit takes its own (cockpit_set_new) unless ~Shared Opponent Cockpits keeps the player's for it. The handles of a
   set other than 0 carry its number (H_SET apart). What the rear view and the eye point need stays the player's. */
typedef struct CockpitSet {
    Digital digital[D_COUNT];
    int relative_tach;   /* RelativeTachometer: tach max is the rev limit, not Range max */
    float rev_limit;
    unsigned seen[H_ALL];
    struct {
        char name[64];
        unsigned char target;
    } tex_seen[TEX_SEEN];
    int tex_seen_n;
    int lcd_top;         /* the LCD's own scroll of the pit menu (+12 of the MFD object, spec_lcd_tableau 4.3) */
    char refused[200];   /* readout backgrounds found whose texture is not a render target (the log's report) */
    Gauge gauge[G_COUNT];
    char rpm_led[32];
    unsigned char led_on[LED_COUNT];
    FullDisplays full;
    CockpitValues val;
    int used;
} CockpitSet;
#define H_SET 512
_Static_assert(H_FULL_END <= H_SET, "the handles of a set fit below the next set's");
#define COCKPIT_SETS GAME_SLOTS
extern PLAT_THREAD_LOCAL CockpitSet *g_cockpit_set;
#define g_digital (g_cockpit_set->digital)
#define g_relative_tach (g_cockpit_set->relative_tach)
#define g_rev_limit (g_cockpit_set->rev_limit)
#define g_seen (g_cockpit_set->seen)
#define g_tex_seen (g_cockpit_set->tex_seen)
#define g_tex_seen_n (g_cockpit_set->tex_seen_n)
#define g_lcd_top (g_cockpit_set->lcd_top)
#define g_refused (g_cockpit_set->refused)
#define g_gauge (g_cockpit_set->gauge)
#define g_rpm_led (g_cockpit_set->rpm_led)
#define g_led_on (g_cockpit_set->led_on)
#define g_full (g_cockpit_set->full)
#define g_val (g_cockpit_set->val)

/* ---- needles on the CPU, only where they can colour (port) ---- raster_quad_ref visits every pixel of the quad's box:
   about 40 000 for the rTrainer's tachometer (a 64 x 256 needle picture drawn 64 x 205 on a 256 x 256 face), 12 to 14
   ms a frame on the console, though the needle itself, 5 % of its picture, covers about 700 of them. Here a needle is
   drawn only over the pixels its shape (NeedleShape) can reach, found row by row from the quad and the shape
   (quad_spans), with raster_quad_ref's own operations (raster_needle): the face comes out the same, bit for bit
   ("facecheck" compares them on every frame). */

/* Emulator tests of the faces (face_test, below): words of autotest.txt. */
#define FACE_TEST_OLD 1
#define FACE_TEST_CHECK 2
#define FACE_TEST_INKS 16

/* NEON or not (port): the needles' short path and the readouts' items have both forms, which give the same pixels; the
   faster one on this machine is kept, from timing. The first compositions alternate between them (PICK_RUNS each, a whole face left out);
   then the one with the lower time per pixel drawn is used, and the log says so ("cockpit faces: ..."). (Vita3K
   emulates NEON much slower than the console runs it, so the answer differs there.) "facescalar" keeps NEON out. */
enum { PICK_NEEDLES, PICK_ITEMS, PICK_KINDS };

/* Port: the box of the texels with alpha among columns reg[0]..reg[2] and rows reg[1]..reg[3] (inclusive) of a picture of
   width sw (box[0] > box[2] when there is none), cached by picture and region; the cache is emptied with the
   pictures (cockpit_reset, a new HUD art). */
#define INK_CACHE 512 /* a power of two: a font's glyphs and the HUD art's regions of three readouts, two places each */

/* cockpit.c: the cockpit's displays; a cockpit info's line read as KEY=value, and up to n numbers of a value. */
extern const char *const k_prefix[G_COUNT];
int key_value(const char *line, const char *key, char *out, size_t cap);
int floats_of(const char *value, float *out, int n);
extern int g_lcd_trace_on;
extern char g_lcd_trace[1600];
void rect_clip(int r[4], int w, int h);
void face_changed(Face *f, const int r[4]);
int handle_set(int handle);
int gauge_rank(const Gauge *g, int index, const char *texture);
float gauge_max(const Gauge *g);
int gauge_of(int handle, int *rank);

/* cockpit_full.c: the full displays (~Full Cockpit Displays). full_parse reads a line of the cockpit info (1 when it is
   one of its keys); full_bind is a material's handle in the current set, 0 none; full_frame the image a handle of the
   full displays shows, -1 for another handle; full_leds holds the game's 32 RPM LEDs off while the cockpit has lamps of
   its own, once they are set for the frame; full_report adds what was bound to the cockpit's report. */
int full_on(void);
int full_parse(const char *line);
int full_bind(const char *material);
int full_frame(int handle);
void full_leds(void);
void full_report(char *out, size_t cap);

/* cockpit_displays.c: what the displays draw. */
unsigned digital_argb(const Digital *d);
void needle_uvs(const Gauge *g, int nw, int nh, float value, float uv[4][2]);

/* cockpit_raster.c: the faces composed on the processor. */
void needle_quad(const Gauge *g, int nw, int nh, float value, float xy[8]);
void quad_box(const float xy[8], int r[4]);
void raster_quad_ref(uint8_t *dst, int dw, int dh, const int clip[4], const float xy[8], const uint8_t *src, int sw, int sh);
int face_test(void);
int pick_neon(int kind);
void pick_done(int kind, uint64_t us, int px);
int gauge_compose(Gauge *g, const float qn[8], const float qp[8]);
int box_area(const float xy[8], const int clip[4], int w, int h);
void face_cost(int slot, const char *name, uint64_t us, int px);
int tga_write(const char *path, const uint8_t *px, int w, int h);
uint8_t *check_buffer(int w, int h);
void check_face(int slot, const char *name, const uint8_t *px, const uint8_t *ref, int w, int h);
void gauge_check(const Gauge *g, int index, const float qn[8], const float qp[8]);
void face_open(Face *f);
void face_close(void);
