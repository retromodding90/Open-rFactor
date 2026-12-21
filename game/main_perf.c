/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The performance lines of log.txt (PC manual "The performance lines of the journal"), the clock's test, the frame's
   clock, and the menus' frame rate. */

#include "ai.h"

#include "display.h"
#include "ffb.h"
#include "glview.h"
#include "main_internal.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "prof.h"
#include "race.h"
#include "ui.h"
#include "vidstats.h"

/* Test words "drawslow=N" and "swapslow=N" (autotest.txt, the emulator): the main thread sleeps N microseconds before
   each swap (a drawing as long as the console's) and after it (the console's wait for its GPU). */
int g_draw_slow_us, g_swap_slow_us;
/* Test word "oldswap" (autotest.txt): the steps are waited for before the swap (the port's former order, kept for
   comparisons). */
int g_swap_serial;

typedef struct PerfTotals {
    GfxGpuTimes gpu;
    uint64_t player_us, ai_us, sleep_us;
    double car_draws, batches, draws;
    unsigned unfocused; /* frames the loop slept without the focus */
} PerfTotals;
static PerfTotals g_perf[PERF_PLACES];
static int g_perf_last = -1; /* the place of the last frame taken */

/* The zones of the card's time a frame as the lines give them: the sun's shadows (its cascades, then the cars' cover
   maps), the main view, the sky, the rear view, the reflections, the tone curve's pass (~Tone Mapping), the air's pass
   (~Sky Haze), the exposure's measure (~Auto Exposure), the beams in the air and the views' copies, the interface,
   the rest (gfx.h GFX_ZONE_OTHER; the frames of the zones' sample scaled to the card's whole time). */
/* The main view's parts in the lines' order (gfx.h GFX_ZONE_V_*), its own zone last: what it draws past them. */
static const struct {
    int zone;
    const char *name;
} VIEW_PARTS[] = {
    {GFX_ZONE_V_SCENE, "its opaque scene"},
    {GFX_ZONE_V_CARS, "its cars"},
    {GFX_ZONE_V_BLENDED, "its blended"},
    {GFX_ZONE_V_VEIL, "the splashes' veil"},
    {GFX_ZONE_V_SPLASH, "the splashes"},
    {GFX_ZONE_V_SPRAY, "the spray"},
    {GFX_ZONE_V_RAIN, "the rain's streaks"},
    {GFX_ZONE_V_DRIPS, "the drips"},
    {GFX_ZONE_V_BEAMS, "its headlights' beams"},
    {GFX_ZONE_VIEW, "its other draws"},
};

static size_t perf_zones_text(char *out, size_t cap, const GfxGpuTimes *g, double f) {
    const uint64_t *ns = g->zone_ns;
    double z, sum = 0.0, sun = 0.0, view;
    size_t at;
    int k;
    /* (the probe of the reading is given apart: one frame in some hundreds has it) */
    for (k = 0; k < GFX_ZONES; k++)
        if (k != GFX_ZONE_SUN_READ) sum += (double)ns[k];
    z = sum > 0.0 ? (double)g->ns * f / sum : 0.0;
    for (k = 0; k < GFX_SUN_CASCADES; k++) sun += (double)ns[GFX_ZONE_CASCADE0 + k];
    sun += (double)ns[GFX_ZONE_COVER];
    at = text_appendf(out, cap, 0, "sun shadows %.2f (cascades", sun * z);
    for (k = 0; k < GFX_SUN_CASCADES; k++)
        at = text_appendf(out, cap, at, " %.2f", (double)ns[GFX_ZONE_CASCADE0 + k] * z);
    /* the main view: its prepass, its ambient occlusion and its parts */
    view = (double)(ns[GFX_ZONE_PREPASS] + ns[GFX_ZONE_AO]);
    for (k = 0; k < (int)(sizeof(VIEW_PARTS) / sizeof(VIEW_PARTS[0])); k++) view += (double)ns[VIEW_PARTS[k].zone];
    at = text_appendf(out, cap, at,
                      ", the cars' cover maps %.2f), the main view %.2f (its depth prepass %.2f, its ambient "
                      "occlusion %.2f; the shadows' reading in it %.2f, its probe's %u pass(es)",
                      (double)ns[GFX_ZONE_COVER] * z, view * z, (double)ns[GFX_ZONE_PREPASS] * z,
                      (double)ns[GFX_ZONE_AO] * z, g->reads ? (double)g->read_ns * 1e-6 / (double)g->reads : 0.0,
                      g->reads);
    for (k = 0; k < (int)(sizeof(VIEW_PARTS) / sizeof(VIEW_PARTS[0])); k++)
        at = text_appendf(out, cap, at, "%s %s %.2f", k ? "," : ";", VIEW_PARTS[k].name,
                          (double)ns[VIEW_PARTS[k].zone] * z);
    return text_appendf(out, cap, at,
                        "), sky and clouds %.2f, rear view %.2f, reflections %.2f, the tone curve %.2f, the rain's "
                        "maps %.2f, the air %.2f, the exposure's measure %.2f, the bloom and glare %.2f, the beams in "
                        "the air and the copies %.2f, the interface %.2f, the rest %.2f",
                        (double)ns[GFX_ZONE_SKY] * z, (double)ns[GFX_ZONE_MIRROR] * z,
                        (double)ns[GFX_ZONE_REFLECTIONS] * z, (double)ns[GFX_ZONE_TONE] * z,
                        (double)ns[GFX_ZONE_RAIN] * z, (double)ns[GFX_ZONE_AIR] * z,
                        (double)ns[GFX_ZONE_EXPOSURE] * z, (double)ns[GFX_ZONE_BLOOM] * z,
                        (double)ns[GFX_ZONE_COPIES] * z, (double)ns[GFX_ZONE_HUD] * z, (double)ns[GFX_ZONE_OTHER] * z);
}

PerfSpan g_pspan;
FrameHead g_frame_head;

static void perf_span_take(int place, const GfxGpuTimes *g) {
    uint64_t now = thread_now_us();
    double clock;
    int k;
    if (g_pspan.at >= g_pspan.n - 1 || (place != PERF_DRIVE && place != PERF_MONITOR) || !race_active()) {
        g_pspan.last_us = 0;
        return;
    }
    clock = race_clock();
    if (clock < (double)g_pspan.t[g_pspan.at]) {
        g_pspan.last_us = now;
        return;
    }
    if (clock >= (double)g_pspan.t[g_pspan.at + 1]) {
        char line[1600];
        double f = g_pspan.gpu.frames ? 1e-6 / (double)g_pspan.gpu.frames : 0.0;
        size_t n = (size_t)snprintf(line, sizeof(line),
                                    "perf span %.2f-%.2f s: %u frames, a frame %.3f ms; the processor's wait for the card %.3f ms; the graphics card %.3f ms (%u "
                                    "frames, %u by zone): ",
                                    (double)g_pspan.t[g_pspan.at], (double)g_pspan.t[g_pspan.at + 1], g_pspan.frames,
                                    g_pspan.frames ? (double)g_pspan.sum_us * 1e-3 / g_pspan.frames : 0.0,
                                    g_pspan.frames ? (double)g_pspan.gpu.wait_us * 1e-3 / g_pspan.frames : 0.0, (double)g_pspan.gpu.ns * f,
                                    g_pspan.gpu.frames, g_pspan.gpu.zone_frames);
        if (n < sizeof(line)) perf_zones_text(line + n, sizeof(line) - n, &g_pspan.gpu, f);
        log_line(line);
        plat_profile_span(-1, 0.0f, 0.0f);
        memset(&g_pspan.gpu, 0, sizeof(g_pspan.gpu));
        g_pspan.frames = 0;
        g_pspan.sum_us = 0;
        g_pspan.at++;
        if (g_pspan.at >= g_pspan.n - 1 && g_pspan.quit) {
            log_line("perf span: the last span ended (perfquit)");
            plat_exit();
        }
        g_pspan.last_us = now;
        return;
    }
    if (!g_pspan.frames && !g_pspan.gpu.frames)
        plat_profile_span(g_pspan.at, g_pspan.t[g_pspan.at], g_pspan.t[g_pspan.at + 1]);
    g_pspan.gpu.frames += g->frames;
    g_pspan.gpu.zone_frames += g->zone_frames;
    g_pspan.gpu.ns += g->ns;
    g_pspan.gpu.wait_us += g->wait_us;
    g_pspan.gpu.read_ns += g->read_ns;
    g_pspan.gpu.reads += g->reads;
    for (k = 0; k < GFX_ZONES; k++) g_pspan.gpu.zone_ns[k] += g->zone_ns[k];
    if (g_pspan.last_us) {
        g_pspan.sum_us += now - g_pspan.last_us;
        g_pspan.frames++;
    }
    g_pspan.last_us = now;
}

/* place < 0: what was summed is let go of (a frame no line counts: the menu of Escape). */
void perf_take(int place) {
    GfxGpuTimes g;
    uint64_t us[PROF_SECTIONS];
    long n[PROFC_COUNTERS];
    unsigned long draws = glview_draws_take();
    unsigned unfocused;
    uint64_t sleep_us = display_sleep_take(&unfocused);
    PerfTotals *t;
    int k;
    gfx_gpu_take(&g);
    prof_take(us, n);
    perf_span_take(place, &g);
    g_perf_last = place;
    if (place < 0 || place >= PERF_PLACES) return;
    t = &g_perf[place];
    t->gpu.frames += g.frames;
    t->gpu.zone_frames += g.zone_frames;
    t->gpu.ns += g.ns;
    t->gpu.wait_us += g.wait_us;
    t->gpu.read_ns += g.read_ns;
    t->gpu.reads += g.reads;
    if (g.ns_max > t->gpu.ns_max) t->gpu.ns_max = g.ns_max;
    for (k = 0; k < GFX_ZONES; k++) t->gpu.zone_ns[k] += g.zone_ns[k];
    t->player_us += us[PROF_PLAYER];
    t->ai_us += us[PROF_AI];
    t->car_draws += (double)n[PROFC_CARS];
    t->batches += (double)n[PROFC_TRACK_DRAWS];
    t->draws += (double)draws;
    t->sleep_us += sleep_us;
    t->unfocused += unfocused;
}

/* The loop's sleep a frame, and the share of the frames it slept without the focus (Inactive Sleep Time). */
static size_t perf_sleep_text(char *out, size_t cap, const PerfTotals *t, int frames) {
    int n = snprintf(out, cap, "the loop's sleep %.2f ms (%d%% of the frames without the focus)",
                     frames > 0 ? (double)t->sleep_us * 1e-3 / frames : 0.0, frames > 0 ? (int)(100.0 * t->unfocused / frames + 0.5) : 0);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

/* The graphics card's part of a line: its time a frame and the longest frame's, then (zones) that time shared among
   the zones as the frames of their sample share theirs (the zones add up to it; a sample of four frames a second
   alone would follow a few odd frames, a load's). */
static size_t perf_gpu_text(char *out, size_t cap, const GfxGpuTimes *g, int zones) {
    double f;
    int n;
    if (!g->frames) {
        n = snprintf(out, cap, "the graphics card not timed");
    } else {
        f = 1e-6 / (double)g->frames;
        n = snprintf(out, cap, zones ? "the graphics card %.2f ms (longest %.1f): " : "the graphics card %.2f ms (longest %.1f)", (double)g->ns * f,
                     (double)g->ns_max * 1e-6);
        if (zones && n >= 0 && (size_t)n < cap) return (size_t)n + perf_zones_text(out + n, cap - (size_t)n, g, f);
    }
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

/* "perf drive:" and "perf monitor:": frames over real_us, the longest frame, the steps' time, the processor's own
   drawing (draw_label), the swap; the place's totals, then started again. */
void perf_place_line(char *out, size_t cap, int place, int frames, uint64_t real_us, uint64_t worst_us, uint64_t steps_us,
                     const char *draw_label, uint64_t draw_us, uint64_t swap_us) {
    PerfTotals *t = &g_perf[place];
    double f = frames > 0 ? 1.0 / (double)frames : 0.0;
    size_t n;
    if (frames <= 0 || !real_us) {
        out[0] = 0;
        return;
    }
    n = (size_t)snprintf(out, cap,
                         "perf %s: %.1f fps, a frame %.2f ms (longest %.1f); the steps %.2f ms (player %.2f, AI %.2f, %d AI cars); %s %.2f ms on "
                         "the processor (of which its wait for the graphics card %.2f), the swap %.2f ms, ",
                         place == PERF_DRIVE ? "drive" : "monitor", (double)frames * 1e6 / (double)real_us, (double)real_us * 1e-3 * f,
                         (double)worst_us * 1e-3, (double)steps_us * 1e-3 * f, (double)t->player_us * 1e-3 * f, (double)t->ai_us * 1e-3 * f,
                         ai_count(), draw_label, (double)draw_us * 1e-3 * f, (double)t->gpu.wait_us * 1e-3 * f, (double)swap_us * 1e-3 * f);
    if (n < cap) n += perf_sleep_text(out + n, cap - n, t, frames);
    if (n < cap) n += (size_t)snprintf(out + n, cap - n, "; ");
    if (n < cap) n += perf_gpu_text(out + n, cap - n, &t->gpu, 1);
    if (n < cap)
        snprintf(out + n, cap - n, "; drawn a frame: %.1f cars, %.0f track batches, %.0f draw calls", t->car_draws * f, t->batches * f, t->draws * f);
    memset(t, 0, sizeof(*t));
}

/* The frame counter in the corner (port choice ~FPS Text: the console cannot press the game's Ctrl+F), drawn straight
   after the HUD; then the game's own counter and gauge (vidstats.h). */
void fps_text(void) {
    static uint64_t t0;
    static int frames;
    static char fps[16];
    uint64_t t = thread_now_us();
    vidstats_frame();
    /* ~FFB Clipping Shown: the port's force feedback asked more than the wheel's range (ffb.h). */
    if (port_on(PORT_FFB_CLIP_TEXT) && ffb_clip_shown()) ui_text_box("12fonttest", 560, 6, 110, 18, 'r', RGBA8(255, 64, 48, 255), "FFB CLIP");
    {
        /* the force feedback's recorder took a mark (ffb.h) */
        int mark;
        char t[24];
        if (ffb_mark_shown(&mark)) {
            snprintf(t, sizeof(t), "FFB MARK %d", mark);
            ui_text_box("12fonttest", 560, 26, 110, 18, 'r', RGBA8(255, 200, 40, 255), t);
        }
    }
    if (!port_on(PORT_FPS_TEXT)) return;
    frames++;
    if (t - t0 >= 1000000) {
        snprintf(fps, sizeof(fps), "%d FPS", (int)(frames * 1000000ull / (t - t0)));
        frames = 0;
        t0 = t;
    }
    ui_text_box("12fonttest", 680, 6, 110, 18, 'r', RGBA8(255, 255, 0, 255), fps);
}

/* Test words "steps=N" (N steps of 1/60 s every driving frame, whatever its time: two runs then step alike) and "nopad"
   (no pad while driving: nobody steers a test run by hand in the emulator; the pad below reads as untouched, its sticks
   at 128, and the game's devices, the three slots and the keyboard of the game's path, read as absent, whatever is
   plugged in). */
int g_fixed_steps;
int g_nopad;
/* Test word "porttexts": the port's texts measured in their places in the eight languages at the first menu frame
   (porttext.h port_texts_check), logged. */
int g_porttexts;

/* Test word "clocktest" (port tool): the session's clock against the real one, at the monitor and in the car. Every 5 s
   of real time a "clock:" line (the real time, the session clock, what each moved since the line before, the frames and
   the steps of 1/60 s between); at each lap of the first four AI cars a "clock lap:" line (the lap on the session clock
   and in real time). A session that follows real time moves its clock 5 s in 5 s and shows each lap alike on both. */
int g_clocktest;
int g_clock_steps;

void clocktest_frame(void) {
    static uint64_t t0, last_us;
    static double last_clock;
    static int frames, last_steps, laps[4];
    static float lap_clock[4];
    static uint64_t lap_us[4];
    uint64_t now;
    int k;
    if (!g_clocktest || !race_active()) return;
    now = thread_now_us();
    frames++;
    if (!t0) {
        t0 = last_us = now;
        last_clock = race_clock();
        last_steps = g_clock_steps;
        for (k = 0; k < 4; k++) laps[k] = -1;
    }
    for (k = 0; k < 4 && k < ai_count(); k++) {
        int n = 0;
        float best, prog, spd;
        ai_timing(k, &n, &best, &prog, &spd);
        if (laps[k] >= 0 && n > laps[k]) {
            char line[200];
            snprintf(line, sizeof(line), "clock lap: AI %d lap %d: session %.3f s, real %.3f s", k, n, (double)(race_clock() - lap_clock[k]),
                     (double)(now - lap_us[k]) / 1e6);
            log_line(line);
        }
        if (n != laps[k]) {
            laps[k] = n;
            lap_clock[k] = race_clock();
            lap_us[k] = now;
        }
    }
    if (now - last_us >= 5000000u) {
        char line[240];
        double real = (double)(now - last_us) / 1e6, clock = race_clock();
        snprintf(line, sizeof(line), "clock: real %.2f s, session %.3f s; +%.3f s session in +%.3f s real (x%.3f), %d frames (%.0f fps), %d steps, %s",
                 (double)(now - t0) / 1e6, clock, clock - last_clock, real, (clock - last_clock) / real, frames, frames / real,
                 g_clock_steps - last_steps, race_driving() ? "in the car" : "at the monitor");
        log_line(line);
        last_us = now;
        last_clock = clock;
        last_steps = g_clock_steps;
        frames = 0;
    }
}

/* The game's clock of a frame, one for the whole loop: in the car and at the monitor alike (the game runs the
   simulation in every frame whatever is shown: the driving views, the monitor or the other pages of a session). The
   time step is the real time between two frames times the game's time scale, up to 0.5 s per frame (spec_perf 2.2,
   spec_commandes 11.3): a slow frame is caught up in full; past that the game slows down; at any frame rate, with or
   without the vertical sync, game time follows real time. Time Acceleration (x30) runs 30 steps of 1/60 s in a frame of
   1/60 s, the same steps as at x1, more of them; a paused session runs none (race_frame_scale). Returns the frame's
   steps of 1/60 s; real_now: the frame's clock (us), frame_s: its real time, game_s: its game time (s), left: the game
   time not yet stepped. */
static struct {
    uint64_t prev;
    float acc;
} g_clock_state;

int frame_clock(float scale, uint64_t *real_now, float *frame_s, float *game_s, float *left) {
    uint64_t now = thread_now_us();
    float frame, game;
    int steps = 0;
    if (g_drive_paused) {
        g_clock_state.prev = 0;
        g_drive_paused = 0;
    }
    frame = g_clock_state.prev ? (float)(now - g_clock_state.prev) / 1e6f : 1.0f / 60.0f;
    g_clock_state.prev = now;
    game = frame * scale;
    if (game > 0.5f) game = 0.5f;
    g_clock_state.acc += game;
    while (g_clock_state.acc >= 1.0f / 60.0f) {
        steps++;
        g_clock_state.acc -= 1.0f / 60.0f;
    }
    /* Port choice, only when the console cannot run the simulation in real time: a step that costs more than 80 % of
       the 1/60 s it simulates (measured: the GT ONE's integrator trying its steps again shorter, 16 ms a step on the
       console). The game's rule above then catches up half a second of steps in every frame, which takes half a
       second: 2 images a second for the same game speed. The frame instead runs what fits in 4/60 s (4 steps at most, 1
       at least) and the rest of the delay is dropped: the game slows down, as the game's own rule already makes it past
       0.5 s, and the picture stays fluid. Never with a simulation faster than that: the steps of the four frames before
       must all have cost that much (one long step, a model loaded inside it, is caught up as the game does). The test is
       the cost of one step against the 1/60 s it simulates, whatever the time scale: Time Acceleration makes more steps,
       not dearer ones, and cannot set the limit off by itself; only a console that cannot hold even x1 meets it, and
       then x30 is held to the same few steps as x1. The cost is measured in the car and at the monitor (step_cost). */
    if (!g_catch_off && g_slow_frames >= 4 && port_on(PORT_CATCHUP_LIMIT)) {
        int most = (int)(4.0f * 1e6f / 60.0f / g_step_cost_us);
        if (most < 1) most = 1;
        if (most > 4) most = 4;
        if (steps > most) {
            steps = most;
            g_clock_state.acc = 0;
            g_catch_limited++;
        }
    }
    if (g_fixed_steps > 0) {
        /* "steps=N": N steps a frame at x1, N x 30 with Time Acceleration (30 at most beyond N: the 0.5 s of the game's
           rule), none while paused; two runs still step alike, in the car and at the monitor. */
        int most = g_fixed_steps > 30 ? g_fixed_steps : 30;
        steps = (int)((float)g_fixed_steps * scale + 0.5f);
        if (scale > 1.0f && steps > most) steps = most;
        g_clock_state.acc = 0;
    }
    if (real_now) *real_now = now;
    if (frame_s) *frame_s = frame;
    if (game_s) *game_s = game;
    if (left) *left = g_clock_state.acc;
    return steps;
}

/* The cost of a frame's steps (us, on whichever core) for the port's catch-up limit (frame_clock): the frames in a row
   whose steps cost more than 80 % of the time they simulate, and their smoothed cost (a sample counts for 4/60 s at
   most). */
void step_cost(uint64_t us, int steps) {
    float cost;
    if (steps <= 0) return;
    cost = (float)us / (float)steps;
    g_slow_frames = cost > 0.8f * 1e6f / 60.0f ? g_slow_frames + 1 : 0;
    if (cost > 4.0f * 1e6f / 60.0f) cost = 4.0f * 1e6f / 60.0f;
    g_step_cost_us = g_step_cost_us > 0 ? g_step_cost_us * 0.8f + cost * 0.2f : cost;
}

/* Leaving the session (code 15, the delayed actions, LEAVE TRACK): a replay's mode goes back to 1 (spec_menus_seance_options
   5.4). The main loop makes the next page the root of the history. */
/* Port tool (log.txt, PORTING "Return to the menu after a session on the console"): the memory right after a session is
   left and again 180 menu frames later (vitaGL gives a texture's memory back a few frames after its last use), and
   while in the menus a "perf menu:" line every 5 s; at the monitor of a session, a "perf monitor:" line every 5 s (PC
   manual "The performance lines of the journal"). g_menu_steps_us, g_menu_swap_us: the monitor's steps and every menu
   frame's swap (Max Framerate, the vertical sync, the graphics card), summed by the menus' loop. */
int g_leave_mem_frames = -1;
static struct {
    uint64_t last, t0, sum, worst, work;
    unsigned frames;
    int place;
} g_menu_perf;
uint64_t g_menu_steps_us, g_menu_swap_us;

void menu_perf_frame(uint64_t work_us) {
    uint64_t now = thread_now_us();
    int place = race_active() ? PERF_MONITOR : PERF_MENU;
    if (g_leave_mem_frames > 0 && --g_leave_mem_frames == 0) glview_mem_log("180 menu frames after leaving the session");
    if (place != g_menu_perf.place || g_perf_last != place) {
        /* From the menus to the monitor or back, or back from the car or its menu of Escape: the line starts again. */
        memset(&g_menu_perf, 0, sizeof(g_menu_perf));
        g_menu_perf.place = place;
        perf_take(-1);
        memset(&g_perf[place], 0, sizeof(g_perf[place]));
        g_menu_steps_us = g_menu_swap_us = 0;
    }
    perf_take(place);
    if (g_menu_perf.last) {
        uint64_t d = now - g_menu_perf.last;
        g_menu_perf.sum += d;
        if (d > g_menu_perf.worst) g_menu_perf.worst = d;
        g_menu_perf.work += work_us;
        g_menu_perf.frames++;
    } else {
        g_menu_perf.t0 = now;
        g_menu_steps_us = g_menu_swap_us = 0;
    }
    g_menu_perf.last = now;
    if (g_menu_perf.frames && now - g_menu_perf.t0 >= 5000000u) {
        char line[1600];
        float n = (float)g_menu_perf.frames;
        if (place == PERF_MONITOR) {
            /* the frame's time on the processor besides its steps and its swap: the menus, the monitor's view, the inputs */
            uint64_t rest = g_menu_perf.sum > g_menu_steps_us + g_menu_swap_us ? g_menu_perf.sum - g_menu_steps_us - g_menu_swap_us : 0;
            perf_place_line(line, sizeof(line), PERF_MONITOR, (int)g_menu_perf.frames, g_menu_perf.sum, g_menu_perf.worst, g_menu_steps_us,
                            "the menus and the drawing", rest, g_menu_swap_us);
        } else {
            size_t k = (size_t)snprintf(line, sizeof(line),
                                        "perf menu: %.1f fps, a frame %.1f ms (longest %.1f), the menus' frame (apps_frame) %.1f ms; ",
                                        n * 1.0e6f / (float)g_menu_perf.sum, (float)g_menu_perf.sum / 1000.0f / n,
                                        (float)g_menu_perf.worst / 1000.0f, (float)g_menu_perf.work / 1000.0f / n);
            if (k < sizeof(line)) k += perf_sleep_text(line + k, sizeof(line) - k, &g_perf[PERF_MENU], (int)g_menu_perf.frames);
            if (k < sizeof(line)) k += (size_t)snprintf(line + k, sizeof(line) - k, "; ");
            if (k < sizeof(line)) perf_gpu_text(line + k, sizeof(line) - k, &g_perf[PERF_MENU].gpu, 0);
            memset(&g_perf[PERF_MENU], 0, sizeof(g_perf[PERF_MENU]));
        }
        if (line[0]) log_line(line);
        g_menu_perf.t0 = now;
        g_menu_perf.sum = g_menu_perf.worst = g_menu_perf.work = 0;
        g_menu_perf.frames = 0;
        g_menu_steps_us = g_menu_swap_us = 0;
    }
}

MenuFrameRate g_mfps;

void menu_fps_toggle(void) {
    g_mfps.on = !g_mfps.on;
    if (!g_mfps.on) {
        g_mfps.fps = 0;
        g_mfps.frames = 0;
        g_mfps.t = 0.0f;
    }
}

void menu_fps_frame(void) {
    uint64_t now = thread_now_us();
    float dt = g_mfps.last ? (float)(now - g_mfps.last) * 1e-6f : 0.0f;
    g_mfps.last = now;
    if (!g_mfps.on) return;
    g_mfps.frames++;
    g_mfps.t += dt;
    if (g_mfps.t > 0.5f) {
        g_mfps.fps = (int)((float)g_mfps.frames / g_mfps.t + 0.5f);
        g_mfps.t = 0.0f;
        g_mfps.frames = 0;
    }
}
