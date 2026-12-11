/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The start-up screen of the texture cache, the race weekend built from the menus, the session left, the kiosk of
   Config.ini's [AUTOLAUNCH], the dedicated server's test step, Car Tool's words and the menus' modes. */

#include "ai.h"

#include "apps.h"
#include "camera.h"
#include "cartool.h"
#include "cmdline.h"
#include "common.h"
#include "dedicated.h"
#include "display.h"
#include "gamerand.h"
#include "glview.h"
#include "kiosk.h"
#include "main_internal.h"
#include "menu.h"
#include "nav.h"
#include "net.h"
#include "plat.h"
#include "race.h"
#include "rfm.h"
#include "settings.h"
#include "sound.h"
#include "texcache.h"
#include "wipertool.h"

static void kiosk_log_field(const char *when);

/* ---- the texture cache's start-up screen (texcache.h) ----
   Test words of autotest.txt: "texmax=N" and "texcache=N" set ~Texture Max Size and ~Texture Cache for the run,
   "texstop=N" stops the conversion after N textures as the player's key does, "texkill=N" quits the program there
   (the game closed in the middle), "texfree=N" takes the card to have N MiB free, "texverify" (or "texverify=N": one entry in N) compares the entries with the
   whole files, "updig" writes a line for every texture handed to vitaGL. */
int g_tc_stop, g_tc_kill, g_tc_verify;

void texcache_kill(void) {
    log_line("texture cache: texkill, the program quits in the middle of the conversion");
    plat_exit();
}

static void tc_mib(char *out, size_t cap, uint64_t bytes) {
    if (bytes >= (1024ull << 20)) snprintf(out, cap, "%u.%u GiB", (unsigned)(bytes >> 30), (unsigned)((bytes >> 20) % 1024u * 10u / 1024u));
    else snprintf(out, cap, "%u MiB", (unsigned)(bytes >> 20));
}

/* One frame of the screen; 1 when the player presses Triangle (go on to the game; in the "no room" message: read). */
int texcache_frame(void *ctx, const TexcacheProgress *p) {
    static unsigned prev = ~0u;
    PlatPad pad;
    char line[160], a[32], b[32];
    unsigned pressed;
    const unsigned white = RGBA8(255, 255, 255, 255), grey = RGBA8(180, 180, 180, 255), amber = RGBA8(255, 200, 120, 255);
    int bar = p->total > 0 ? (int)(800.0f * (float)p->done / (float)p->total) : 0;
    (void)ctx;
    memset(&pad, 0, sizeof(pad));
    plat_pad_read(&pad);
    /* A key held when the screen comes up does not count. */
    pressed = pad.buttons & ~prev;
    prev = pad.buttons;
    glview_begin();
    glview_rect(0, 0, SCREEN_W, SCREEN_H, RGBA8(0, 0, 0, 255));
    glview_text(80, 120, amber, "Preparing the car textures (once: they are kept on the memory card)");
    if (p->phase == 2) {
        tc_mib(a, sizeof(a), p->need_bytes);
        tc_mib(b, sizeof(b), p->free_bytes);
        glview_text(80, 190, white, "Not enough room on the memory card for the texture cache.");
        snprintf(line, sizeof(line), "%d textures to convert: %s needed, %s free.", p->total, a, b);
        glview_text(80, 225, white, line);
        glview_text(80, 260, grey, "Nothing is converted: the game works, the cars load as before.");
        glview_text(80, 295, grey, "Free some room, or set ~Texture Cache=\"0\" in rfvita_options.ini.");
        glview_text(80, 380, white, "TRIANGLE: go on to the game");
    } else {
        if (p->phase == 0) snprintf(line, sizeof(line), "Looking for the large textures: %d of %d new or changed files", p->done, p->total);
        else if (p->phase == 3) snprintf(line, sizeof(line), "Checking the entries (test): %d of %d", p->done, p->total);
        else snprintf(line, sizeof(line), "Textures converted: %d of %d%s", p->done, p->total, p->failed ? " (some left to the load)" : "");
        glview_text(80, 190, white, line);
        glview_rect(80, 225, 800, 14, RGBA8(60, 60, 60, 255));
        glview_rect(80, 225, (float)bar, 14, RGBA8(255, 170, 40, 255));
        if (p->phase == 1) {
            tc_mib(a, sizeof(a), p->read_bytes);
            tc_mib(b, sizeof(b), p->written_bytes);
            snprintf(line, sizeof(line), "%s read, %s written; %u min %02u s so far", a, b, p->elapsed_s / 60u, p->elapsed_s % 60u);
            glview_text(80, 260, grey, line);
            if (p->left_s >= 0) snprintf(line, sizeof(line), "About %d min %02d s left", p->left_s / 60, p->left_s % 60);
            else snprintf(line, sizeof(line), "Time left: measuring...");
            glview_text(80, 295, white, line);
        }
        if (p->phase != 3) {
            glview_text(80, 380, white, "TRIANGLE: play now (the rest is done at the next start)");
            glview_text(80, 415, grey, "The game's files are not changed. Quitting is safe: it goes on from here.");
        }
    }
    display_limit_screen();
    glview_swap();
    /* A test run has nobody to read the "no room" message. */
    if (p->phase == 2 && g_auto.on) return 1;
    return (pressed & PLAT_BTN_TRIANGLE) != 0;
}
char g_delayed[MENU_NAME];

/* The kiosk's state (kiosk_launch below). */
static int g_kiosk_saved_mode = -1;
int g_kiosk_quick;       /* the launched QuickRace's weekend: race only, Race Length 0.05 */
int g_kiosk_req;         /* the load asked for by the launch, taken with the menus' requests */
int g_kiosk_music_held;  /* The music stopped by the way back, until a session is left again */
int g_kiosk_music;       /* the launched session has the menus' music */

/* Practice is a test day; race weekends run the sessions ticked in the player file with the rFm's lengths. The race
   options are the current mode's (spec_reglages E.0): the championship's season values, the QUICK values otherwise. */
void build_weekend(RaceWeekend *w) {
    static const char *const run_keys[6] = {"Run Practice1", "Run Practice2", "Run Practice3", "Run Practice4", "Run Qualify", "Run Warmup"};
    const Rfm *rfm = apps_rfm();
    int i, field;
    memset(w, 0, sizeof(*w));
    settings_champ(nav_game_mode() == GAME_MODE_CHAMPIONSHIP);
    settings_multi(nav_game_mode() == GAME_MODE_MULTIPLAYER);
    /* Quick Race (2) has no button in UI.OSC: it runs as a race weekend. */
    w->test_day = nav_game_mode() == GAME_MODE_PRACTICE || nav_game_mode() == GAME_MODE_NONE;
    for (i = 0; i < 6; i++) {
        /* Quick Race goes to the race at once (mode 2 -> session 7). */
        w->run[i] = nav_game_mode() != GAME_MODE_QUICKRACE && settings_value(run_keys[i], i == 0 || i >= 4) > 0;
        w->minutes[i] = rfm ? rfm->session_minutes[i] : 0;
    }
    if (nav_game_mode() == GAME_MODE_MULTIPLAYER && net_role() != NET_ROLE_CLIENT) {
        /* A multiplayer server: Multiplayer.ini's lengths in place of the GDB's (spec_seances 3.1; 0 the GDB's). */
        w->mp_minutes[0] = net_option("Practice 1 Time", 20);
        w->mp_minutes[4] = net_option("Qualifying Time", 10);
        w->mp_minutes[5] = net_option("Warmup Time", 5);
        w->mp_qual_laps = (int)net_option("Qualifying Laps", 255);
    }
    /* Race length (computed against the track in race_load): Race Finish Criteria 0 % of the track's distance and
       time (Race Length), 1 laps, 2 time, 3 laps and time. */
    w->finish_criteria = (int)settings_value("Race Finish Criteria", 1);
    w->race_length = settings_value("Race Length", 0.1f);
    /* The kiosk's QuickRace sets CURNT Race Length to 0.05 (in the option's bounds). */
    if (g_kiosk_quick) w->race_length = 0.05f;
    w->race_laps = (int)settings_value("Race Laps", 5);
    w->race_minutes = settings_value("Race Time", 120);
    if (g_auto.on && g_auto.laps > 0) {
        w->finish_criteria = 1;
        w->race_laps = g_auto.laps;
    }
    if (net_role() == NET_ROLE_CLIENT && net_server()) {
        /* A multiplayer client: the server's race laps and minutes (its sessions come with them, race_net_sessions). */
        w->finish_criteria = 3;
        w->race_laps = net_server()->race_laps;
        w->race_minutes = net_server()->race_minutes;
    }
    w->pit_kph[0] = rfm ? rfm->normal_pit_kph : 0;
    w->pit_kph[1] = rfm ? rfm->race_pit_kph : 0;
    /* Starting Pos (spec_reglages E.1) places the player when the weekend has no qualifying: n, or at random in
       1..N with 0 ("Random"), N the field with the player. With a qualifying session (or in a championship, where the
       player starts last) the race grid comes from qualifying. */
    field = 1 + (apps_ai_count() < ai_opponents_max() ? apps_ai_count() : ai_opponents_max());
    w->first_kind = apps_champ_first_session();
    if (w->first_kind > 0) {
        /* A championship: the season's grid (CurrentGridPosition + 1), the player last at its first weekend
           (spec_championnat 2.4). */
        static int grid[GAME_SLOTS];
        w->grid_n = apps_champ_grid(grid, GAME_SLOTS);
        w->grid_of_slot = grid;
        w->grid_slot = w->grid_n > 0 ? grid[0] : field - 1;
    } else if (nav_game_mode() == GAME_MODE_CHAMPIONSHIP || (!w->test_day && w->run[4])) {
        w->grid_slot = field - 1;
    } else {
        int p = (int)settings_value("Starting Pos", 0);
        if (p >= 105) {
            /* 105, "Selected Season": the whole grid from the GDB's Qualifying list. */
            static int grid[GAME_SLOTS];
            w->grid_n = apps_season_grid(grid, GAME_SLOTS);
            w->grid_of_slot = grid;
            w->grid_slot = w->grid_n > 0 ? grid[0] : 0;
        } else {
            if (p <= 0) p = game_rand() % field + 1;
            if (p > field) p = field;
            w->grid_slot = p - 1;
        }
    }
    w->rfm = rfm;
}

void leave_session(void) {
    /* In multiplayer the session's leave closes the network (spec_multijoueur 8.8.1): a host's server closes with it
       (his clients see "Connection lost"), a client leaves its server. */
    if (net_role() != NET_ROLE_NONE) net_close("left");
    /* A championship's session left: the race carried to the season, the files saved, once. */
    apps_champ_leave();
    race_unload();
    glview_mem_log("after leaving the session");
    g_leave_mem_frames = 180;
    if (nav_game_mode() == GAME_MODE_REPLAY) nav_set_game_mode(GAME_MODE_PRACTICE);
}

/* ---------- The kiosk of Config.ini's [AUTOLAUNCH] (spec_petits_systemes 9, kiosk.h) ---------- The launch: QuickRace
   keeps the game mode and the "no local player" switch, sets Quick Race and a session without the player's car, arms
   the director (1 to 15 s), the race at 5 % of the track's length (CURNT Race Length 0.05) and loads the selected track
   (the monitor); Movie opens DEMO_PAGE; the other modes only mark the launch. The way back: the session left, the main
   menu, what was kept put back, the director disarmed, the music stopped. */

static void kiosk_log(const char *what) {
    char line[400], note[300];
    kiosk_note(note, sizeof(note));
    snprintf(line, sizeof(line), "%s (%s)", what, note);
    log_line(line);
}

void kiosk_launch(void) {
    int mode = kiosk_mode();
    if (kiosk_vcr_file()[0]) {
        /* VCRFile: the game puts the name in its setup and counts the field again; no replay is opened. */
        char line[PATH_CAP + 80];
        snprintf(line, sizeof(line), "kiosk: VCRFile \"%s\" kept (no replay opened, as the game)", kiosk_vcr_file());
        log_line(line);
    }
    if (mode == KIOSK_QUICKRACE) {
        g_kiosk_saved_mode = nav_game_mode();
        race_set_no_player(1);
        apps_set_no_player(1);
        nav_set_game_mode(GAME_MODE_QUICKRACE);
        apps_set_game_mode(GAME_MODE_QUICKRACE);
        camera_director_arm(1, 15);
        g_kiosk_quick = 1;
        g_kiosk_req = APPS_REQ_LOAD_TRACK;
    } else if (mode == KIOSK_MOVIE) {
        nav_open("DEMO_PAGE");
    }
    kiosk_set_launched(1);
    kiosk_log("kiosk: launched");
}

/* The launched session's first frame: the director armed again, the TV channel's module 1, the bars closing over 3 s,
   the music coming in over 3 s while its volume is above 0. */
void kiosk_session_first(void) {
    if (kiosk_mode() != KIOSK_QUICKRACE) return;
    camera_director_arm(1, 15);
    race_kiosk_begin();
    if (settings_value("Music Volume", 0.35f) > 0) {
        sound_music_fade_in(3.0f);
        g_kiosk_music = 1;
    }
    kiosk_log("kiosk: in the session");
    kiosk_log_field("first frame");
}

/* (test log) The launched session's field: the order, the watched car, the session. */
static void kiosk_log_field(const char *when) {
    int cap = race_field_n(), n, i;
    RaceStanding *st = malloc((size_t)(cap > 0 ? cap : 1) * sizeof(RaceStanding));
    char line[1200];
    size_t len;
    if (!st) return;
    n = race_standings(st, cap);
    len = (size_t)snprintf(line, sizeof(line), "kiosk: %s, %s, no player %d, %d cars, watched AI %d, director %d:", when, race_session_name(),
                           race_no_player(), n, race_follow_ai(), camera_director_armed());
    for (i = 0; i < n && len < sizeof(line); i++)
        len += (size_t)snprintf(line + len, sizeof(line) - len, " %d.%s%s(%d laps)", i + 1, st[i].player ? "PLAYER " : "", st[i].name, st[i].laps);
    log_line(line);
    free(st);
}

/* ---------- Step 5: the dedicated server (spec_multijoueur 7; docs/MULTIPLAYER.md, "Step 5: the dedicated server and
   its votes") ----------
   The dedicated server is dedicated.exe, a closed program of Open-rFactor's releases (dedicated.h): its start, its
   pace, its circuits, its window and its stop are its own files; rfpc.exe links dedicated_public.c, where +dedicated
   only says where the server is. Here the main loop asks it (ded_turn, ded_request, ded_track_loaded) and leaves out,
   while it runs (ded_on), what a server without a player has not: no video, no sound, no menus drawn or read, no
   input, no HUD, nothing drawn. */

/* The test words of the AI's damage on a dedicated server, whose autotest never drives ("aipart" with "aiat=",
   "hubwatch"): the dedicated program's turn runs them (DedHost test_step). */
void ded_test_step(void) {
    if (g_auto.on && race_active()) {
        autotest_ai();
        hubwatch_step();
    }
}

/* The multiplayer's mode, where the folders of Mods are not read (modfs.h modfs_set_folders; the user's decision: the
   multiplayer reads the archives of Mods only): its pages (game mode 5), a server or a client, the dedicated server,
   the test words' server and join. */
int mods_online(void) {
    return ded_on() || nav_game_mode() == GAME_MODE_MULTIPLAYER || net_role() != NET_ROLE_NONE || net_test_host() || net_test_join()[0];
}

MenuRejoin g_menu_rejoin;

/* A word of the command line ("+cartool", "+wipertool"), standing alone. */

/* Car Tool (cartool.h): +cartool, the launcher's Tools page, opens its home; +wipertool "<rFm>" "<VEH>" ["<track>"] opens
   it on that series' car, its wipers (the module of wipertool.h). The series and the car of its studio (cartool_studio_frame,
   no session), and the session of its "Try in a race" (the test words opponents=0 weather=3 and the track; main.c adds
   race and drive when it is asked), written before the n bytes of autotest.txt in text (its words after them still
   read); the new count. A space of a name is written '?', which test_word_name turns back. Car Tool is cartool.exe's
   (a closed program of the releases): in rfpc.exe cartool_start says it is absent and the words are not added, so that
   the game goes on as without them. */
int cartool_words(char *text, size_t cap, int n) {
    const char *c = plat_command_line(), *p = c ? strstr(c, "+wipertool") : 0;
    char arg[3][64], words[256];
    int k, w;
    if (cmdline_has_word("+cartool")) {
        static const char k_words[] = "opponents=0 weather=3\n";
        w = (int)strlen(k_words);
        if ((size_t)w + (size_t)n + 1 > cap || !cartool_start("", "", "", 0)) return n;
        memmove(text + w, text, (size_t)n);
        memcpy(text, k_words, (size_t)w);
        return n + w;
    }
    if (!p || !cmdline_has_word("+wipertool")) return n;
    p += 10;
    for (k = 0; k < 3; k++) {
        size_t m = 0;
        arg[k][0] = 0;
        while (*p == ' ') p++;
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++) {
                /* a space as '?' (no Windows file name has one): the test words end at a space (test_word_name) */
                if (m + 1 < sizeof(arg[k])) arg[k][m++] = *p == ' ' ? '?' : *p;
            }
            if (*p == '"') p++;
        } else if (*p && *p != '+' && *p != '-') {
            /* a name without quotes (a shell that quotes only what has a space): up to the next space */
            for (; *p && *p != ' '; p++) {
                if (m + 1 < sizeof(arg[k])) arg[k][m++] = *p;
            }
        }
        arg[k][m] = 0;
    }
    w = snprintf(words, sizeof(words), "opponents=0 weather=3%s%s%s%s%s%s\n", arg[0][0] ? " rfm=" : "", arg[0], arg[1][0] ? " veh=" : "", arg[1],
                 arg[2][0] ? " track=" : "", arg[2]);
    if (w <= 0 || (size_t)w + (size_t)n + 1 > cap) return n;
    test_word_name(arg[0]);
    test_word_name(arg[1]);
    test_word_name(arg[2]);
    if (!cartool_start(arg[0], arg[1], arg[2], &g_wiper_module)) return n;
    memmove(text + w, text, (size_t)n);
    memcpy(text, words, (size_t)w);
    return n + w;
}

/* Leaving the launched session. 1 when the main menu was opened. */
int kiosk_leave(void) {
    int mode = kiosk_mode(), menu = 0;
    if (race_active()) kiosk_log_field("leaving");
    if (race_active()) leave_session();
    if (mode == KIOSK_QUICKRACE || mode == KIOSK_REPLAY) menu = nav_open(PAGE_MAIN);
    if (kiosk_launched() && mode == KIOSK_QUICKRACE) {
        race_set_no_player(0);
        apps_set_no_player(0);
        if (g_kiosk_saved_mode >= 0) {
            nav_set_game_mode(g_kiosk_saved_mode);
            apps_set_game_mode(g_kiosk_saved_mode);
        }
        camera_director_disarm();
        race_kiosk_end();
        if (settings_value("Music Volume", 0.35f) > 0) g_kiosk_music_held = 1;
    }
    g_kiosk_saved_mode = -1;
    g_kiosk_quick = 0;
    g_kiosk_music = 0;
    kiosk_set_launched(0);
    kiosk_idle_reset();
    kiosk_log("kiosk: back to the main menu");
    return menu;
}

/* A loaded session asks for confirmation first (the delayed action is then "Run delayed Action"); in the same mode the
   monitor is shown again. */
void goto_mode(const char *code, int mode, const char *page) {
    if (race_active()) {
        if (nav_game_mode() == mode) {
            nav_open(PAGE_MONITOR);
            return;
        }
        str_copy(g_delayed, sizeof(g_delayed), code);
        nav_open(PAGE_CONFIRM);
        return;
    }
    nav_set_game_mode(mode);
    nav_open(page);
}
