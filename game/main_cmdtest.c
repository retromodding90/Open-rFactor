/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The test words of the controller file's commands (cmdtest, bindwatch, the steps' commands) and the pictures' test
   words (vehs, menushots, raceshots, crewpics). */

#include "apps.h"
#include "cartool.h"
#include "common.h"
#include "controls.h"
#include "crew.h"
#include "fsutil.h"
#include "glview.h"
#include "hud.h"
#include "main_internal.h"
#include "nav.h"
#include "physics.h"
#include "plat.h"
#include "race.h"
#include "spin.h"
#include "stepin.h"
#include "track.h"

#include <math.h>

/* Test word "cmd=NAME[@T][+D][,NAME...]" (autotest.txt, repeatable; PORTING "Commands: the game's 133 commands"): the
   command NAME (its key in the controller file, '_' for a space, or the name the controls page shows, or "#n" its number
   in the file) is held D seconds (one frame without) T seconds after getting in the car (without: 1 s after the item
   before, the first at 5 s), through the same reading as the pad (controls_test_hold: mode, front, axis). With "steps=N"
   the seconds count frames (60 a second), so that two runs press at the same frame. Shorthands: "pausetest" (Pause at 20
   and 25 s), "timeacc" (Time Acceleration at 20 and 40 s), "cmdtest" (every command bound to nothing once, in the file's
   order, every 0.5 s from 10 s; Pause and Time Acceleration pressed again 0.25 s later). The log gets each change of a
   command's reading ("cmd: t ... value ... pressed ..."), every message, and a state line every second around the
   presses. */
#define CMDT_MAX 200
static struct {
    short cmd;
    unsigned char state; /* 0 waiting, 1 held, 2 done */
    float t, d, t_on;
} g_cmdt[CMDT_MAX];
static int g_cmdt_n, g_cmdtest;
/* Test word "bindwatch" (port tool): every change of a command's "pressed" byte as the frame read it from the real
   devices (a key of the PC's keyboard included), in the car and at the monitor, with what it did that one can see: the
   race's message, the camera, the pause, the instant replay, the time scale (bindwatch_log). */
static int g_bindwatch;
static int g_cmdt_frames = -1; /* driving frames since the first getting in, -1 before */
static uint64_t g_cmdt_t0;
static float g_cmdt_now;
static unsigned char g_cmdt_used[CTL_COUNT], g_cmdt_prev_on[CTL_COUNT];
static float g_cmdt_prev_v[CTL_COUNT];

static void cmdt_add(int cmd, float t, float d) {
    if (cmd < 0 || g_cmdt_n >= CMDT_MAX) return;
    g_cmdt[g_cmdt_n].cmd = (short)cmd;
    g_cmdt[g_cmdt_n].t = t;
    g_cmdt[g_cmdt_n].d = d;
    g_cmdt[g_cmdt_n].state = 0;
    g_cmdt_used[cmd] = 1;
    g_cmdt_n++;
}

/* The items of one "cmd=" word, up to the first blank. */
static void cmdt_parse(const char *p) {
    float t = g_cmdt_n ? g_cmdt[g_cmdt_n - 1].t + 1.0f : 5.0f;
    while (*p > ' ') {
        char name[64], line[120];
        float d = 0;
        int k = 0, cmd;
        while (*p > ' ' && *p != ',' && *p != '@' && *p != '+' && k < (int)sizeof(name) - 1) name[k++] = *p++;
        name[k] = 0;
        if (*p == '@') t = (float)strtod(p + 1, (char **)&p);
        if (*p == '+') d = (float)strtod(p + 1, (char **)&p);
        while (*p > ' ' && *p != ',') p++;
        if (*p == ',') p++;
        cmd = controls_find(name);
        snprintf(line, sizeof(line), "cmd: test item \"%s\" = %s at %.2f s, held %.2f s", name, cmd >= 0 ? controls_name(cmd) : "UNKNOWN", t, d);
        log_line(line);
        cmdt_add(cmd, t, d);
        t += 1.0f;
    }
}

/* Test word "shots=t1,t2,..." (port tool): the screen written to <port dir>/shot_NN.tga at those times of the test (in
   seconds, counted as the cmd= presses are), for the pictures of a run (the headlights' at night). */
static float g_shot_t[16];
static int g_shot_n, g_shot_done;
/* Test word "menushots=f1,f2,..." (port tool, the showroom's pictures): with "page=", the screen written to
   <port dir>/menu_NN.tga at those frames of the menus held by the test (the pages open at frame 40), and every row of
   the page's lists logged; "veh=" then picks the series' car first (frame 30), so that the showroom shows it. */
static int g_menushot_f[16];
int g_menushot_n, g_menushot_done;
/* Test word "vehs=A+B+C" (port tool, the showroom as a player goes through it): with "page=", the series' cars A, B, C
   picked in turn from frame 30, one every "vehstep=N" frames (120 without), so that the showroom loads each after the
   one before; menushots= takes the pictures. */
char g_vehs[256];
int g_vehstep = 120;
/* "skin=NAME" (port tool, with page= and veh=): that skin of the car picked at frame 30, chosen at frame 35. */
char g_test_skin[64];

void vehs_frame(int frame) {
    char name[64];
    const char *p = g_vehs;
    int i, k, at;
    if (!g_vehs[0] || frame < 30 || (frame - 30) % g_vehstep) return;
    at = (frame - 30) / g_vehstep;
    for (i = 0; i < at && p; i++) {
        p = strchr(p, '+');
        if (p) p++;
    }
    if (!p || !*p) return;
    for (k = 0; p[k] && p[k] != '+' && k + 1 < (int)sizeof(name); k++) name[k] = p[k];
    name[k] = 0;
    {
        char line[128];
        snprintf(line, sizeof(line), "vehs: car %d %s at frame %d: %s", at, name, frame, apps_test_vehicle(name) ? "picked" : "not found in the series");
        log_line(line);
    }
}

/* A list's row in the log (menushot_lists). */
static void menushot_row(void *ctx, const AppsRow *r) {
    char line[300];
    int *n = ctx;
    snprintf(line, sizeof(line), "menushot: row %d: %s", (*n)++, r->text ? r->text : "");
    log_line(line);
}

/* Every list of the page in the picture, row by row (all of its rows, those the list shows and the others). */
static void menushot_lists(void) {
    const Page *pg = nav_page();
    int i;
    for (i = 0; pg && i < pg->gizmo_count; i++) {
        const Gizmo *g = &pg->gizmos[i];
        char line[160];
        int n = 0, sel = 0, first = 0, visible = 0, count;
        if (!apps_is_list(g->kind)) continue;
        count = apps_list_model(g, g->w, g->h, menushot_row, &n, &sel, &first, &visible);
        snprintf(line, sizeof(line), "menushot: list %s: %d rows, %d shown from row %d", g->kind, count, visible,
                 first);
        log_line(line);
    }
}

void menushots_frame(int frame) {
    while (g_menushot_done < g_menushot_n && frame >= g_menushot_f[g_menushot_done]) {
        char path[PATH_CAP], line[PATH_CAP + 64];
        snprintf(path, sizeof(path), "%s/menu_%02d.tga", plat_port_dir(), g_menushot_done);
        glview_shot(path);
        snprintf(line, sizeof(line), "menushot %d at frame %d: %s", g_menushot_done, frame, path);
        log_line(line);
        menushot_lists();
        g_menushot_done++;
    }
}
/* Test word "crewpics=a,b,..." (port tool, the animated crew, crew.h): the screen written to <port dir>/crew_NN.tga a
   seconds after the crew's service started (a plain number), after its release ("r" then the number), after the crew
   went away ("g" then the number) or after it was called ("c" then the number, its last call), on the session's clock
   as the crew saw it, or at that clock's moment ("a" then the number: a crew called again, Le Mans's, its men's
   plans again): the pittest stop starts on the wall clock, so its moments are not known in advance. With
   "crewpicsquit", the program ends 30 frames after the last one.
   Test word "crewcam=role:az:dist:h[:ahead],..." (port tool, the men's close pictures): picture k seen from entry k, a
   view of the crew's man of that role (crew.h crew_test_view), followed until it is taken, turned round him as far as
   its lines to his hips, chest and head need to be clear of walls, of his car, of his garage and of the fuel
   trolley (crewpic_clear_view); with "crewsolo" he is drawn alone. Test word "crewlist=name" (port tool, the men's
   sheets: more pictures than the words hold): after those, a picture for each line of <port dir>/name, its moment as
   in "crewpics=", a space, then its view as in "crewcam=".
   Test word "crewslot=N": the crew of the car of slot N pictured, on its clock (the player's, 0, by default). */
typedef struct {
    float t, cam[4]; /* its moment after its ref's (above), its view's (crewcam=) */
    char ref, role[32]; /* role: "" no view of its own */
} CrewPic;
static CrewPic *g_crewpic;
static int g_crewpic_cap, g_crewpic_n, g_crewpic_done, g_crewpic_quit, g_crewsolo, g_crewslot;
static float g_crewpic_turn; /* the turn round the man of the view now (crewpic_clear_view) */
static float g_crewpic_dist; /* and its distance from him (m) */
static int g_crewpic_lines; /* and how many of its lines to him are clear: 3, or his chest's alone */

/* Picture k (room made for it; 0 none). */
static CrewPic *crewpic_at(int k) {
    return LIST_ROOM(g_crewpic, g_crewpic_cap, k + 1) ? &g_crewpic[k] : 0;
}

/* A picture's moment at p (a number, or r, g, c or a then a number); the characters read, 0 none. */
static int crewpic_moment(const char *p, CrewPic *c) {
    const char *q = p;
    char *end;
    c->ref = *q == 'r' || *q == 'g' || *q == 'c' || *q == 'a' ? *q++ : 't';
    c->t = (float)strtod(q, &end);
    return end == q ? 0 : (int)(end - p);
}

/* A picture's view at p (role:az:dist:h[:ahead]); the characters read, 0 none. */
static int crewpic_view(const char *p, CrewPic *c) {
    int len = 0, n;
    while (p[len] > ' ' && p[len] != ':' && len < 31) len++;
    memcpy(c->role, p, (size_t)len);
    c->role[len] = 0;
    c->cam[3] = 0.0f;
    if (sscanf(p + len, ":%f:%f:%f:%f", &c->cam[0], &c->cam[1], &c->cam[2], &c->cam[3]) < 3) {
        c->role[0] = 0;
        return 0;
    }
    for (n = len; p[n] > ' ' && p[n] != ','; n++) {
    }
    return n;
}

/* "crewlist=": a picture for each line of the file (its moment, its view), after the others. */
static void crewpic_list(const char *name) {
    char path[PATH_CAP], line[PATH_CAP + 64];
    uint8_t *data;
    size_t size;
    const char *p;
    port_dir_path(path, sizeof(path), name);
    if (!read_file(path, &data, &size)) {
        snprintf(line, sizeof(line), "crewlist: %s not read", path);
        log_line(line);
        return;
    }
    for (p = (const char *)data; *p; p++) {
        CrewPic *c;
        int n;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        c = *p ? crewpic_at(g_crewpic_n) : 0;
        n = c ? crewpic_moment(p, c) : 0;
        if (n > 0) {
            p += n;
            while (*p == ' ' || *p == '\t') p++;
            p += crewpic_view(p, c);
            g_crewpic_n++;
        }
        while (*p && *p != '\n') p++;
        if (!*p) break;
    }
    free(data);
    snprintf(line, sizeof(line), "crewlist: %d pictures in all after %s", g_crewpic_n, path);
    log_line(line);
}

/* Test word "raceshots=T0,DT,N" (port tool, the soft pieces' sequences): N pictures of the screen (<port dir>/race_NN.tga)
   from T0 seconds of the session's clock after the green, one every DT seconds of that clock (a run at any frame rate
   takes them at the same moments of the race). */
static float g_rshot_t0 = -1.0f, g_rshot_dt, g_rshot_green = -1.0f;
/* Test word "shotlogonly" (port tool): "raceshots", "shots" and "seqmenu" log their moments without reading the
   screen back (the pictures taken outside: Vita3K's window, where its read back without surface sync is black and the
   emulator sometimes stops after it). */
int g_shot_log_only;
static int g_rshot_n, g_rshot_done;

void raceshots_frame(void) {
    static int after;
    float t;
    /* The program ends 30 frames after the last picture. */
    if (g_rshot_t0 >= 0.0f && g_rshot_done >= g_rshot_n && ++after == 30) {
        log_line("raceshots: the last picture taken, the test ends");
        plat_exit();
    }
    if (g_rshot_t0 < 0.0f || g_rshot_done >= g_rshot_n || !race_active() || !race_green()) return;
    t = race_clock();
    if (g_rshot_green < 0.0f || t < g_rshot_green) g_rshot_green = t;
    if (t - g_rshot_green >= g_rshot_t0 + g_rshot_dt * (float)g_rshot_done) {
        char path[PATH_CAP], line[PATH_CAP + 64];
        snprintf(path, sizeof(path), "%s/race_%02d.tga", plat_port_dir(), g_rshot_done);
        if (!g_shot_log_only) glview_shot(path);
        snprintf(line, sizeof(line), "raceshot %d at %.2f s after the green: %s, view %s", g_rshot_done, t - g_rshot_green, path, race_camera_name());
        log_line(line);
        g_rshot_done++;
    }
}

void cmdt_read(const char *text) {
    const char *t;
    g_shot_log_only = strstr(text, "shotlogonly") != 0;
    t = strstr(text, "raceshots=");
    if (t) {
        float a = -1.0f, b = 0.1f;
        int n = 0;
        if (sscanf(t + 10, "%f,%f,%d", &a, &b, &n) == 3 && a >= 0.0f && n > 0) {
            g_rshot_t0 = a;
            g_rshot_dt = b;
            g_rshot_n = n > 99 ? 99 : n;
        }
    }
    for (t = strstr(text, "cmd="); t; t = strstr(t + 4, "cmd=")) {
        if (t == text || t[-1] <= ' ') cmdt_parse(t + 4);
    }
    t = strstr(text, "shots=");
    /* (Not the end of "raceshots=".) */
    while (t && t != text && t[-1] > ' ') t = strstr(t + 6, "shots=");
    if (t) {
        const char *p = t + 6;
        while (*p > ' ' && g_shot_n < (int)(sizeof(g_shot_t) / sizeof(g_shot_t[0]))) {
            char *end;
            float v = (float)strtod(p, &end);
            if (end == p) break;
            g_shot_t[g_shot_n++] = v;
            p = *end == ',' ? end + 1 : end;
        }
    }
    t = strstr(text, "spinyaw=");
    if (t) spin_test_yaw((float)atof(t + 8));
    t = strstr(text, "wtscript=");
    if (t) {
        char name[96];
        int k = 0;
        for (t += 9; *t > ' ' && k + 1 < (int)sizeof(name); t++) name[k++] = *t;
        name[k] = 0;
        cartool_script(name);
    }
    t = strstr(text, "menushots=");
    if (t) {
        const char *p = t + 10;
        while (*p > ' ' && g_menushot_n < (int)(sizeof(g_menushot_f) / sizeof(g_menushot_f[0]))) {
            char *end;
            long v = strtol(p, &end, 10);
            if (end == p) break;
            g_menushot_f[g_menushot_n++] = (int)v;
            p = *end == ',' ? end + 1 : end;
        }
    }
    t = strstr(text, "crewpics=");
    if (t) {
        const char *p = t + 9;
        CrewPic *c;
        int n;
        while (*p > ' ' && (c = crewpic_at(g_crewpic_n)) != 0 && (n = crewpic_moment(p, c)) > 0) {
            g_crewpic_n++;
            p += n;
            if (*p == ',') p++;
        }
        g_crewpic_quit = strstr(text, "crewpicsquit") ? 1 : 0;
    }
    g_crewsolo = strstr(text, "crewsolo") != 0;
    t = strstr(text, "crewslot=");
    g_crewslot = t ? atoi(t + 9) : 0;
    t = strstr(text, "crewcam=");
    if (t) {
        const char *p = t + 8;
        CrewPic *c;
        int k = 0, n;
        while (*p > ' ' && (c = crewpic_at(k)) != 0 && (n = crewpic_view(p, c)) > 0) {
            k++;
            p += n;
            if (*p == ',') p++;
        }
    }
    t = strstr(text, "crewlist=");
    if (t) {
        char name[96];
        int k = 0;
        for (t += 9; *t > ' ' && k + 1 < (int)sizeof(name); t++) name[k++] = *t;
        name[k] = 0;
        crewpic_list(name);
        if (strstr(text, "crewpicsquit")) g_crewpic_quit = 1;
    }
    if (strstr(text, "pausetest")) {
        cmdt_add(CTL_PAUSE, 20.0f, 0);
        cmdt_add(CTL_PAUSE, 25.0f, 0);
    }
    if (strstr(text, "timeacc")) {
        cmdt_add(CTL_TIME_ACCELERATION, 20.0f, 0);
        cmdt_add(CTL_TIME_ACCELERATION, 40.0f, 0);
    }
    g_cmdtest = strstr(text, "cmdtest") != 0;
    g_bindwatch = strstr(text, "bindwatch") != 0;
}

/* "cmdtest", at the first getting in (the bindings are read): every command bound to nothing, in the file's order. */
static void cmdt_all_unbound(void) {
    int c;
    float t = 10.0f;
    char line[96];
    for (c = 0; c < CTL_COUNT; c++) {
        if (controls_assigned(c)) continue;
        cmdt_add(c, t, 0);
        if (c == CTL_PAUSE || c == CTL_TIME_ACCELERATION) cmdt_add(c, t + 0.25f, 0);
        t += 0.5f;
    }
    snprintf(line, sizeof(line), "cmd: cmdtest, %d presses from 10 s to %.1f s", g_cmdt_n, t);
    log_line(line);
}

/* Whether the first `lines` of the lines from eye v to the man's chest, hips and head (the view's target v + 3 raised
   by k_up) meet none of the track's walls (track_collide: the garages' fronts and pillars, the pit wall), nor his car,
   his garage's inside or the fuel trolley (crew_test_view_clear); a hand's close view (c's role "role/l", "role/r"):
   its line to his fist alone, its eye outside his own body (g_crewpic_through: its line may cross the damage crew's
   pieces). */
static int g_crewpic_through;
static int crewpic_lines_clear(const CrewPic *c, const float v[6], int lines) {
    static const float k_up[] = {0.45f, 0.1f, 0.8f}; /* m over the view's target: his chest, his hips, his head */
    float p[3], t, n[3];
    int j;
    if (strchr(c->role, '/')) {
        return !track_collide(v, v + 3, &t, n, 0) && crew_test_view_clear(g_crewslot, v, v + 3) &&
               crew_test_view_body(g_crewslot, c->role, v, v + 3, g_crewpic_through);
    }
    for (j = 0; j < lines && j < (int)(sizeof(k_up) / sizeof(k_up[0])); j++) {
        memcpy(p, v + 3, sizeof(p));
        p[1] += k_up[j];
        if (track_collide(v, p, &t, n, 0) || !crew_test_view_clear(g_crewslot, v, p)) return 0;
    }
    return 1;
}

/* A close view's eye lowered or raised from its asked height when none of its turns is clear: under or over the piece
   his hand holds; then the same with its line through the pieces, the eye alone outside them (before 14 December 2026
   the old nose's men's hands under the nose they carried had no clear view, their pictures black from inside it). */
static const float k_close_rise[] = {0.0f, -0.45f, 0.45f}; /* m */

/* crewpic_clear_view's search with the eye rise metres over the asked height: its turns round the man, 12.5 degrees at
   a time, at the asked distance, then nearer him, the first whose lines are clear (crewpic_lines_clear; a man's view
   then with his chest's line alone: g_crewpic_lines). 1: found (v, g_crewpic_turn, g_crewpic_dist), 0: he is not
   drawn, -1: none clear. */
static int crewpic_turns(const CrewPic *c, float v[6], float rise) {
    static const float nearer[] = {1.0f, 0.6f, 0.4f}; /* the asked distance's share */
    const int turns = 29, dists = (int)(sizeof(nearer) / sizeof(nearer[0]));
    /* (a close view tests its one line: one round) */
    const int rounds = strchr(c->role, '/') ? 1 : 2;
    float cam[4], turn;
    int k;
    for (k = 0; k < rounds * dists * turns; k++) {
        /* (0, +12.5, -12.5, +25, ... -175) */
        turn = 12.5f * (float)((k % turns + 1) / 2) * ((k % turns) % 2 ? 1.0f : -1.0f);
        memcpy(cam, c->cam, sizeof(cam));
        cam[0] += turn;
        cam[1] *= nearer[k / turns % dists];
        cam[2] += rise;
        g_crewpic_lines = k < dists * turns ? 3 : 1;
        if (!crew_test_view(g_crewslot, c->role, cam, g_crewsolo, v, v + 3)) return 0;
        if (crewpic_lines_clear(c, v, g_crewpic_lines)) {
            g_crewpic_turn = turn;
            g_crewpic_dist = cam[1];
            return 1;
        }
    }
    return -1;
}

/* Picture c's view (eye v, target v + 3): the first clear one of crewpic_turns (his rig or a pillar before his legs:
   his chest's line alone), a close view's at its height, then lower and higher, then through the pieces
   (k_close_rise); the asked one when none is (g_crewpic_turn: the turn, 999). 0: he is not drawn. */
static int crewpic_clear_view(const CrewPic *c, float v[6]) {
    const int close_view = strchr(c->role, '/') != 0;
    const int rises = close_view ? (int)(sizeof(k_close_rise) / sizeof(k_close_rise[0])) : 1;
    int k, found = -1;
    for (k = 0; k < (close_view ? 2 : 1) * rises && found < 0; k++) {
        g_crewpic_through = k >= rises;
        found = crewpic_turns(c, v, k_close_rise[k % rises]);
    }
    g_crewpic_through = 0;
    if (found >= 0) return found;
    g_crewpic_turn = 999.0f;
    g_crewpic_dist = c->cam[1];
    return crew_test_view(g_crewslot, c->role, c->cam, g_crewsolo, v, v + 3);
}

#define HAND_VIEW_NEAR_M 0.05f /* m: a hand's close view's near plane (its eye 0.12 m clear of the man: crew.c) */

/* "crewpics=": the picture due now, in the car (cmdtest_frame) or at the monitor (the frame's loop: a stop left by
   Escape, "A stop that ends early"). */
void crewpics_frame(void) {
    const CrewPic *c = g_crewpic_done < g_crewpic_cap ? &g_crewpic[g_crewpic_done] : 0;
    if (c && c->role[0]) {
        float v[6];
        race_test_view_near(strchr(c->role, '/') ? HAND_VIEW_NEAR_M : 0.0f);
        if (crewpic_clear_view(c, v)) race_test_view_world(v);
    }
    if (g_crewpic_done < g_crewpic_n) {
        float ct[5], at;
        int have = crew_test_clock(g_crewslot, ct);
        int base = c->ref == 'r' ? 2 : c->ref == 'g' ? 3 : c->ref == 'c' ? 4 : 1;
        at = c->ref == 'a' ? c->t : ((have >> base) & 1) ? ct[base] + c->t : -1.0f;
        if (at >= 0.0f && (have & 1) && ct[0] >= at) {
            char path[PATH_CAP], line[PATH_CAP + 200];
            snprintf(path, sizeof(path), "%s/crew_%02d.tga", plat_port_dir(), g_crewpic_done);
            glview_shot(path);
            snprintf(line, sizeof(line),
                     "crewpic %d at %.2f s (%c%+.2f): %s, view %s, turned %+.0f (999: no clear one) at %.1f m%s",
                     g_crewpic_done, ct[0], c->ref, c->t, path, race_camera_name(), c->role[0] ? g_crewpic_turn : 0.0f,
                     c->role[0] ? g_crewpic_dist : 0.0f,
                     c->role[0] && g_crewpic_lines == 1 && g_crewpic_turn < 999.0f ? ", his chest's line only" : "");
            log_line(line);
            g_crewpic_done++;
        }
    } else if (g_crewpic_quit && g_crewpic_n && ++g_crewpic_quit > 30) {
        log_line("crewpics: the last picture taken, the test ends (crewpicsquit)");
        plat_exit();
    }
}

/* Before the frame's reading: the time of the test, and each command held or let go. */
void cmdtest_frame(void) {
    float held[CTL_COUNT];
    int i, c;
    crewpics_frame();
    if (!g_cmdt_n && !g_cmdtest && !g_shot_n) return;
    if (g_cmdt_frames < 0) {
        g_cmdt_frames = 0;
        g_cmdt_t0 = thread_now_us();
        if (g_cmdtest) cmdt_all_unbound();
    }
    g_cmdt_now = g_fixed_steps > 0 ? (float)g_cmdt_frames / 60.0f : (float)(thread_now_us() - g_cmdt_t0) / 1e6f;
    g_cmdt_frames++;
    while (g_shot_done < g_shot_n && g_cmdt_now >= g_shot_t[g_shot_done]) {
        char path[PATH_CAP], line[PATH_CAP + 64];
        snprintf(path, sizeof(path), "%s/shot_%02d.tga", plat_port_dir(), g_shot_done);
        if (!g_shot_log_only) glview_shot(path);
        snprintf(line, sizeof(line), "shot %d at %.2f s: %s, view %s", g_shot_done, g_cmdt_now, path, race_camera_name());
        log_line(line);
        g_shot_done++;
    }
    memset(held, 0, sizeof(held));
    for (i = 0; i < g_cmdt_n; i++) {
        if (g_cmdt[i].state == 0 && g_cmdt_now >= g_cmdt[i].t) {
            g_cmdt[i].state = 1;
            g_cmdt[i].t_on = g_cmdt_now;
        } else if (g_cmdt[i].state == 1 && (g_cmdt[i].d <= 0 || g_cmdt_now >= g_cmdt[i].t_on + g_cmdt[i].d)) {
            g_cmdt[i].state = 2;
        }
        if (g_cmdt[i].state == 1) held[g_cmdt[i].cmd] = 1.0f;
    }
    for (c = 0; c < CTL_COUNT; c++) {
        if (g_cmdt_used[c]) controls_test_hold(c, held[c]);
    }
}

/* After the reading: every change of a tested command's value or "pressed" byte. */
void cmdtest_log(const ControlState *cs) {
    int c;
    if (!g_cmdt_n) return;
    for (c = 0; c < CTL_COUNT; c++) {
        char line[200];
        if (!g_cmdt_used[c] || (cs->value[c] == g_cmdt_prev_v[c] && cs->pressed[c] == g_cmdt_prev_on[c])) continue;
        snprintf(line, sizeof(line), "cmd: t %.2f %s (file %d, internal %d, mode %d) value %.2f pressed %d", g_cmdt_now, controls_name(c), c,
                 controls_internal(c), controls_mode(c), cs->value[c], cs->pressed[c]);
        log_line(line);
        g_cmdt_prev_v[c] = cs->value[c];
        g_cmdt_prev_on[c] = cs->pressed[c];
    }
}

/* "bindwatch": after a frame's reading (in the car, at the monitor), each change of a "pressed" byte, then each change
   of what the commands show: the message, the camera, the pause, the instant replay, the time scale. */
void bindwatch_log(const ControlState *cs, const char *where) {
    static unsigned char prev[CTL_COUNT];
    static char said[160], view[48], watch[64];
    static int paused = -1, instant = -1, driving = -1;
    static float scale = -1.0f;
    static uint64_t t0;
    char line[600], note[240], *cut;
    float t;
    int c;
    if (!g_bindwatch) return;
    if (!t0) t0 = thread_now_us();
    t = (float)(thread_now_us() - t0) / 1e6f;
    for (c = 0; c < CTL_COUNT; c++) {
        if (cs->pressed[c] == prev[c]) continue;
        prev[c] = cs->pressed[c];
        snprintf(line, sizeof(line), "bindwatch: %.2f %s %s (file %d, mode %d) pressed %d value %.2f", (double)t, where, controls_name(c), c,
                 controls_mode(c), cs->pressed[c], (double)cs->value[c]);
        log_line(line);
    }
    if (!race_active()) return;
    /* The watched car and the free view's switch (the note's head, before the free view's angles). */
    race_camera_note(note, sizeof(note));
    cut = strstr(note, " (pitch");
    if (cut) *cut = 0;
    if (race_driving() != driving || race_paused() != paused || race_instant_active() != instant || race_time_acc() != scale ||
        strcmp(view, race_camera_name()) != 0 || strcmp(watch, note) != 0) {
        driving = race_driving();
        paused = race_paused();
        instant = race_instant_active();
        scale = race_time_acc();
        str_copy(view, sizeof(view), race_camera_name());
        str_copy(watch, sizeof(watch), note);
        snprintf(line, sizeof(line), "bindwatch: %.2f state %s, camera %s, paused %d, instant replay %d, time scale %g, session clock %.2f, %s", (double)t,
                 driving ? "in the car" : "at the monitor", view, paused, instant, (double)scale, (double)race_clock(), watch);
        log_line(line);
    }
    if (strcmp(race_message(), said) != 0) {
        str_copy(said, sizeof(said), race_message());
        if (said[0]) {
            snprintf(line, sizeof(line), "bindwatch: %.2f message \"%s\"", (double)t, said);
            log_line(line);
        }
    }
}

/* Around the presses: every message the race says, and every second the session's clock, the pause, the scale and the
   steps of the frame. */
void cmdtest_state(float scale, int steps) {
    static char said[160];
    static int last_sec = -1000;
    float first = 1e9f, last = -1e9f;
    int i, sec;
    char line[600], clock[32];
    if (!g_cmdt_n) return;
    if (strcmp(race_message(), said) != 0) {
        str_copy(said, sizeof(said), race_message());
        if (said[0]) {
            snprintf(line, sizeof(line), "cmd: t %.2f message \"%s\"", g_cmdt_now, said);
            log_line(line);
        }
    }
    for (i = 0; i < g_cmdt_n; i++) {
        if (g_cmdt[i].t < first) first = g_cmdt[i].t;
        if (g_cmdt[i].t + g_cmdt[i].d > last) last = g_cmdt[i].t + g_cmdt[i].d;
    }
    sec = (int)floorf(g_cmdt_now);
    if (sec == last_sec || g_cmdt_now < first - 3.0f || g_cmdt_now > last + 10.0f) return;
    last_sec = sec;
    race_session_clock(clock, sizeof(clock));
    {
        char cam[240];
        const char *box[4];
        int box_sel = 0;
        race_camera_note(cam, sizeof(cam));
        snprintf(line, sizeof(line),
                 "cmd state: t %.2f, game clock %.3f s, monitor \"%s\", paused %d, PAUSED shown %d, time scale %g, frame scale %g, steps %d, "
                 "camera %s, %.1f km/h, headlights %d, limiter %d, in the lane %d, menu of Escape %d; %s",
                 g_cmdt_now, race_clock(), clock, race_paused(), hud_message_find("PAUSED"), race_time_acc(), scale, steps, race_camera_name(),
                 race_speed_kph(), race_headlights_shown(), race_limiter(), race_in_pits(), race_exit_menu(box, 4, &box_sel) > 0, cam);
    }
    log_line(line);
}

/* The once-a-frame commands against the frame's steps (spec_commandes 1.3, 1.4; PORTING "Commands of a frame without a
   step"). The game runs its world loop at every frame: the commands read once a frame (modes 0 and 1: cameras,
   headlights, Speed Limiter, Pit Request, Ignition, Starter, Restart Race, the aids...) act at every frame (at the head
   of the world loop); the port's act on the frame's first step. A frame that runs no step keeps them for the next frame
   that runs one: the simulation has not moved meanwhile, so they act on the same state, a step later at most. A paused
   frame gives those frames' cameras to race_paused_input and drops the rest. The commands the player's step reads
   (pedals, steering, paddles, Neutral, the direct gears, TC Override, Launch Control) are the input layer's, step by
   step (stepin.h): a frame without a step gives them to the passes its game time holds. */
static struct {
    int any;        /* pend holds commands */
    RaceInput pend; /* the once-a-frame commands of the frames without a step */
} g_stepcmd;

void step_commands(RaceInput *in, int steps, float scale) {
    int c;
    if (steps > 0 || scale <= 0) {
        RaceInput *p = &g_stepcmd.pend;
        if (!g_stepcmd.any) return;
        in->driving_cameras |= p->driving_cameras;
        in->onboard_cameras |= p->onboard_cameras;
        in->swingman_camera |= p->swingman_camera;
        in->tracking_cameras |= p->tracking_cameras;
        in->spectator_cameras |= p->spectator_cameras;
        in->headlights |= p->headlights;
        in->speed_limiter |= p->speed_limiter;
        in->reset |= p->reset;
        in->pit_request |= p->pit_request;
        in->starter |= p->starter;
        in->ignition |= p->ignition;
        if (in->select_gear == PHYS_NO_GEAR) in->select_gear = p->select_gear;
        if (!in->shift) in->shift = p->shift;
        for (c = 0; c < RACE_COMMANDS; c++) {
            if (controls_mode(c) != CTL_MODE_HOLD && !race_frame_command(c)) in->cmd_on[c] |= p->cmd_on[c];
        }
        g_stepcmd.any = 0;
        return;
    }
    {
        RaceInput *p = &g_stepcmd.pend;
        if (!g_stepcmd.any) {
            memset(p, 0, sizeof(*p));
            p->select_gear = PHYS_NO_GEAR;
        }
        p->driving_cameras |= in->driving_cameras;
        p->onboard_cameras |= in->onboard_cameras;
        p->swingman_camera |= in->swingman_camera;
        p->tracking_cameras |= in->tracking_cameras;
        p->spectator_cameras |= in->spectator_cameras;
        p->headlights |= in->headlights;
        p->speed_limiter |= in->speed_limiter;
        p->reset |= in->reset;
        p->pit_request |= in->pit_request;
        p->starter |= in->starter;
        p->ignition |= in->ignition;
        if (in->select_gear != PHYS_NO_GEAR) p->select_gear = in->select_gear;
        if (in->shift) p->shift = in->shift;
        for (c = 0; c < RACE_COMMANDS; c++) {
            /* Not those race_commands_frame took at this frame already (the aids, the camera manager's presses). */
            if (controls_mode(c) != CTL_MODE_HOLD && !race_frame_command(c)) p->cmd_on[c] |= in->cmd_on[c];
        }
        g_stepcmd.any = 1;
    }
}

/* Out of the car: nothing kept for the next one (the game's player object, made again with its car), the input layer
   at rest. */
void step_commands_reset(void) {
    memset(&g_stepcmd, 0, sizeof(g_stepcmd));
    stepin_reset();
}
