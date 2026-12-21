/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the program's frame (main.c and main_*.c) share and nothing else reads: the menus' state, the
   test words' state, and the functions one of these files calls in another. */
#pragma once

#include "controls.h"
#include "display.h"
#include "glview.h"
#include "hud.h"
#include "menu.h"
#include "net.h"
#include "race.h"
#include "texcache.h"
#include "textinput.h"
#include "uikeys.h"
#include "plat.h"

#include <math.h>

/* The screen the frames are drawn at (display.h: the surface's real size; 960 x 544 on the Vita, a window that may
   change size on a PC): the 3D views take all of it, the HUD and the menus their zone. */
#define SCREEN_W display_screen_w()
#define SCREEN_H display_screen_h()

/* The game's images of a button under the game's mouse (~Touch Gestures off; spec_pc_video 9.8.2): the button's state
   picks its frame of the AttributeSet: 0 at rest, 2 under the pointer, 1 chosen (a branch open), 3 chosen under the
   pointer, and the left button held on it counts as chosen (the pressed image: 3, the pointer staying on it while the
   button is held); a frame the set lacks draws no image. A frame with SubAnimFrames plays them, one every AnimDelta
   seconds from the state's change, once (AnimRule 0, the last kept) or looped (1). Its caption takes Font1 at rest,
   Font2 chosen or under the pointer, Font3 in state 3. The finger (the Vita) keeps the port's images: frame 1 under the
   cursor, 2 chosen. */
typedef struct ButtonImages {
    int on;               /* the game's mouse this frame */
    const Gizmo *hover;   /* the widget it is over (kept while a button is held) */
    const Gizmo *pressed; /* the button its left button holds */
    float dt;             /* the frame's time: the sub-frames' clock */
    const Gizmo *anim;    /* the button whose frame plays: its state, sub-frame and clock */
    int state, sub;
    float t;
    int x, y;             /* the pointer in the menus' space */
    int drag;             /* the left button drags the showroom */
    int drag_right;       /* the right button is held on the showroom */
} ButtonImages;

/* The d-pad's Pit Menu Dec / Inc (port addition, spec_hud 6): released within 0.5 s it is the pit menu key; held
   0.5 s it turns the MFD page once (Dec back, Inc forward). The PC game has no long press. */
typedef struct HoldKey {
    float t;  /* seconds held, < 0 when up */
    int fired;
} HoldKey;

/* Test word "camseq=T:V,T:V,..." (port tool, the measures of perf/sun-shadows: the same views at the same moments of
   every run): at the session's clock T (s) the camera V (camfix's numbers), once each: the player's in the car, the
   monitor's at the monitor (with "tomonitor=T": a tester's case, the car in its garage). */
#define CAMSEQ_MAX 16
typedef struct CameraSequence {
    int n, done;
    float t[CAMSEQ_MAX];
    int v[CAMSEQ_MAX];
} CameraSequence;

/* ---- The performance lines of log.txt (port tool, written without any test word: PC manual "The performance lines
   of the journal") ----
   "perf drive:" with each block of measures of the driving frames (every 5 s in the car), "perf monitor:" every 5 s at
   the monitor, "perf menu:" every 5 s in the menus. At each frame's end, what was summed since the frame before goes
   to the totals of the place that frame was in (perf_take), so that a line counts its own frames only: the graphics
   card's time, by zone on a sample of the frames (gfx_gpu_take: the backend's timestamps, read once the frame's slot
   comes back, never waited for), the player's physics and the AI (prof_take), the car draws, the track's batches and the draw calls
   (glview_draws_take), the loop's sleep (Active and Inactive Sleep Time, display_sleep_take). All of it was measured
   before but the zones' timestamps and the sleep's length; nothing here allocates. */
enum { PERF_DRIVE, PERF_MONITOR, PERF_MENU, PERF_PLACES };

/* Test word "perfspan=T0,T1,..." (port tool, the measures of perf/sun-shadows; PC manual "The performance lines of the
   journal"): the driving and monitor frames whose session clock is in [T0, T1), then [T1, T2)..., summed, and a
   "perf span:" line at each span's end: its frames, their mean time end to end, the processor's wait for the card,
   the card's time by zone (every frame of the span in the zones' sample with rfpc's test option ZoneEveryFrame=1);
   with "perfquit" the program ends after the last. With "steps=1" a span holds the same frames in every run. */
#define PSPAN_MAX 16
typedef struct PerfSpan {
    int n, at, quit;
    float t[PSPAN_MAX];
    GfxGpuTimes gpu;
    unsigned frames;
    uint64_t last_us, sum_us;
} PerfSpan;

/* The frame's parts before its steps, us (main.c, for the "perf long:" line): a program's own turn (addon.h), the
   multiplayer's datagrams, the models made on their own thread put in their bodies (spin_bodies_frame). */
typedef struct FrameHead {
    uint64_t addon, net, bodies;
} FrameHead;
extern FrameHead g_frame_head;

/* What the menu's codes and buttons change besides the page (nav.c holds the pages and the game mode). */
typedef struct Nav {
    int *branch;
    int *running;
    char *status;
    size_t cap;
} Nav;

/* Pages the exe opens by name in its codes and buttons (spec_menus_avant_piste 1.3). */
#define PAGE_MAIN "MAIN MENU"

#define PAGE_MONITOR "MONITORPAGE"
#define PAGE_CONFIRM "CHAMPIONSHIP START NEW SEASON WANING"
#define PAGE_EXIT "EXIT GAME"

/* "mpdlprobe" (test, with mpdl=; dlbox_probe): the box's answers pressed in turn as the player presses them, each only
   logged (the box stays open): the press under way (0..5: Download with the mouse, Enter, the pad's Start; Refuse with
   the mouse, Escape, the pad's Circle), its frame, the answer it gave (0 none, 1 Download, 2 Refuse), the mouse's point
   and buttons for a theme's input (mouse). */
typedef struct DownloadProbe {
    int on, step, frame, answered, mouse;
    float x, y;
    unsigned buttons;
} DownloadProbe;

/* "mpusedtest" (test, protocol 19's cars in use, ~MP Used Cars): the client's way through the pages (mpused_frame), with
   "mpusedveh=FILE.veh" (a car in use to try), "mpusedfree=FILE.veh" (the free car then), "mpusedhold=S" (CLIENT TEAM
   SELECT kept S s before the free car's LOAD CIRCUIT, its picture at the end), "mpusedskip" (LOAD CIRCUIT not refused
   for a car in use: the server's own refusal). */
typedef struct UsedCarsTest {
    int on, started, visits, in_team, step, joined, menu_shot;
    float hold;
    uint64_t t0;
    char veh[64], free[64];
} UsedCarsTest;

typedef struct AutotestState {
    int on, stage, race, drive, log, fine, frame, laps, grid, camtest, cam_step, cam_hold, to_monitor, pittest, seasontest, to_replay, cchsave, gaintest;
    int pitcall; /* "pitcall" (with "pittest"): the stop asked 8 s before the car is put on its box; 2 "pitstopgo" */
    int tyrelist; /* "tyrelist" (port tool): 3 s after the green, the player's compounds as the garage and the pit menu write them */
    int startwait;  /* "startwait=N" (port tool): a step of the start that waits N seconds (the start's watch) */
    int crashtest;  /* "crashtest" (port tool), the crash's report at the end of the start: 1 a write at address 0, 2
                       ("crashtest=stack") calls without end (a stack overflow) */
    uintptr_t crashtest_at; /* that address, 0, kept in a variable so that the compiler leaves the write */
    int cam_row, cam_view, cam_wait, cam_cycle, cam_drive; /* "camrow=K", "camview=NAME", "camwait=S", "camcycle=S" of camhold; "camdrive=S" */
    int cam_fix, cam_fixed; /* "camfix=tv|nose|swing|track": the player's camera set once in the car and kept (pictures) */
    int slow_time;          /* "slowtime" with camfix: the game's time at 0.12 (Ctrl+G) once in the car (pictures of motion) */
    int aiwear, aihit, aipart, aipit, ai_done;
    float ai_at;
    /* "aipart=X,Y,Z,J[,DX,DY,DZ]": the hit's car-space point and impulse (default the nose, 20 000 N s) and the push
       (default backward); "plpart=X,Y,Z,J,T[,DX,DY,DZ]": the player's car takes such a hit T seconds after the green (its
       damage only, no push), N times at once with a ninth value N. */
    float aipart_at[7], plpart_at[9];
    int aipart_given, aipart_dir, plpart, plpart_t0, plpart_dir;
    /* "plpart2=X,Y,Z,J,T" (the soft pieces' tests): a second hit of the player's car, pushed backward, T s after the
       green; "piecelog": each piece's state (hanging, torn off, its mounts' and crease's strength taken) every half
       second of the driving frames after the green. */
    float plpart2_at[5];
    int plpart2, plpart2_t0, piecelog;
    int catalog; /* "catalog": every rFm's cars in the log */
    char page[160]; /* "page=A,B": show these menu pages instead of loading a track (see autotest_open_pages) */
    char rfm[64];  /* "rfm=FILE.rfm": this series for the run, the profile's choice left as it is */
    char veh[64];  /* "veh=FILE.veh": the player's car for the run, among the series' cars, the profile's choice left as it is */
    uint64_t cam_t0, pit_t0, ai_t0;
    char track[48]; /* "track=NAME": the circuit to load */
    int opponents;  /* "opponents=N": the AI cars of the race weekend (stage E tests); -1 the profile's */
    float long_ms;  /* "longframe=N": the driving frames logged as long past N ms ("perf long:"; 0: 50 ms) */
    float jump_ms;  /* "jumpframe=N": the driving frames N ms over the median of the 31 before them logged ("perf
                       long:") */
    int session;    /* "session=N" (without "race"): the weekend's N-th session after the first (the monitor's Next Session) */
    /* Autocalibrate AI Mode and the kiosk (spec_petits_systemes 2, 9): "testday" a test day with opponents (Private
       Test Day 0, Testing mode), "autocal" the key at 1, "chat=TEXT@T" TEXT typed in the chat at the session clock T
       ("_" for a space, "~" for an underscore: the game's ISI_ words), "kiosk" the run stays in the menus (the main menu's idle counter), "kioskkey=T" a key T s into
       the kiosk's session. All for the run only, never saved. */
    int testday, autocal, kiosk, chat_sent;
    /* "tomonitor=T": the player leaves the car for the monitor at the session clock T (the monitor's page, as Escape),
       nothing else pressed. "redrive=T": at the monitor, the monitor's DRIVE pressed at the session clock T (the car
       prepared from the garage's setup, then the player in it, apps_test_drive), as the player does after Escape.
       "redrivereal=S": the same DRIVE S seconds of real time after "tomonitor" left the car (the session's clock waits
       while the monitor's instant replay plays: Auto Monitor Replay). */
    float to_monitor_at, redrive_at, redrive_real;
    uint64_t redrive_real_us;
    /* "crewescape=S" (port tool, the animated crew): Escape S seconds after the crew's release (the pittest stop starts on
       the wall clock; S < 0: before it, during the service); "crewdrive=S": the monitor's DRIVE S seconds after that
       Escape; "crewnext=S": the weekend's next session S seconds after it (as the monitor's NEXT SESSION). "nextat=T"
       (port tool): at the monitor, the weekend's next session at the session's clock T (next_at: when it is due) */
    float crew_escape, crew_drive, crew_next, next_at;
    /* "moncam=G" (port tool): at the monitor, 3 s after "tomonitor" or "crewescape" left the car, the monitor's camera
       button of group G pressed (0 driving, 1 onboard, 2 swingman, 3 spectator, 4 tracking: race_camera_press) */
    int mon_cam;
    float mon_cam_at;
    /* "escmenu=T,S[,C]" (port tool): the menu of Escape opened at the session clock T in the car, closed S seconds later
       (the wall clock's: the menu pauses the session) by its choice C (0 Cancel, 1 Exit To Monitor, 2 Restart Race);
       esc_state 0 waiting, 1 open, 2 done */
    float esc_at, esc_hold;
    int esc_choice, esc_state, esc_frames;
    uint64_t esc_t0;
    float kiosk_key, chat_at;
    char chat[96];
    uint64_t kiosk_t0;
} AutotestState;

/* Test word "seq=ITEM,ITEM,..." (autotest.txt, with track=NAME; PORTING "The newlib heap, decoding and raising
   the textures"): several race loads in one run, back to the main menu between two, as a player does in one session. An
   item with '=' is an option for the loads that follow, in use for the run only and never saved (Texture_Detail=1:
   the key's spaces written '_'; "filter=CLASS|CLASS" is the opponents' class filter, in place of the career's;
   "series=FILE.rfm" changes the series as the series list does, without writing the profile's choice); any other item
   is a car of the series (FILE.veh), loaded on the track, kept
   "seqsecs=N" seconds (25) once the session is up, then left by the main menu's way out (leave_session). The menu
   then runs 3 s (the showroom loads its car, vitaGL gives the session's memory back) before the next item.
   "seqmenu=F" (PORTING "Return to the menu after a session on the console"): the menus are held F frames before the
   first load and after each session (180 without), and their screen is written to <port dir>/seqmenu_NN.tga at the
   last of them, before the next load (NN 00 the menu before the first session). With "seqmenu=F", a "series=" item
   holds the menus F frames again after the change, with their picture, before the next item (PORTING "Change of
   series (port choice)": the new series' showroom, and as many frames of its menus before the load as a start on it
   gives). "open=NAME" opens that page of the menus ('+' for a space), as a button would (the menus' reload with
   ~Mod Menus 1 then keeps the player on it; not "page=", the word that holds the run in the menus). */
typedef struct MenuSequence {
    char items[16][48];
    int n, at, menu_frames;
    int secs;
    int hold; /* "seqmenu=F": the menus' frames before each load, a picture at the last; 0 the default (30 / 180, none) */
    int shots;
    int quit; /* "seqquit": the program ends after the last item's menu (the emulator's runs end by themselves) */
    uint64_t t0;
    char *status; /* the menus' help band's start line (main's status), cap bytes */
    size_t status_cap;
    /* "seedload" (port tool, PORTING "Change of series (port choice)"): the game's generator seeded again just before
       each load, with seed=N's value (1 without): two runs whose menus drew a different count before the load (a start
       on a series, a change to it) load the same field and drive the same session */
    int seed_load;
    unsigned seed;
} MenuSequence;

/* Test word "wingshots=T1,T2,..." (port tool, PORTING "Soft pieces in the replays and at the monitor (port choice)"): a
   picture of the screen at each moment Ti of the time drawn (the session's clock live, the replay's time in a replay:
   the same moment of the race), up to 32 moments, in each place the run passes through: in the car (<port
   dir>/ws_live_II.tga), at the monitor (ws_mon_II), in an instant replay in the car (ws_inst_II), in the monitor's
   instant replay (ws_monrp_II), in a file played in the studio (ws_file_II); each place takes each moment once, at the
   first frame drawn at or past it (less than 0.5 s past: a moment jumped over is left), its time in the log. With
   "viewat=" the pictures of every place are taken from the same place in the watched car's space (with "camfix=swing
   camfixnow" in the car; at the monitor its swingman camera on the player's car; the studio's clip is given the
   swingman camera). "softrerun": the replays run the soft pieces again instead of drawing their records (the port's
   former way: the comparison's "before"). The run records (Record Replays for the run). "wingstudio=S": at the
   session's clock S (in the car or at the monitor) the session is left (its .Vcr written), the REPLAY page opened and
   its first file played in the studio from 1 s before the first moment; the program ends 30 frames after the studio's
   last picture (without "wingstudio": 30 frames after the last picture of the monitor). */
#define WSHOT_MAX 32
#define WSHOT_PLACES 5

/* A client of a dedicated server that loads its next circuit, or a machine that goes back to the first server (the two
   machines' return, step 5's rest) (net_rejoin_take): joined again from the menus, every 5 s for 2 minutes while the
   server reloads, CLIENT TEAM SELECT's LOAD CIRCUIT pressed with the car kept. */
typedef struct MenuRejoin {
    int on, loading; /* loading: its LOAD CIRCUIT pressed, the ready message due once the track is loaded */
    int pick;        /* protocol 19: the server refused the car (Unique Vehicle Check): CLIENT TEAM SELECT, nothing pressed */
    char addr[80];
    uint64_t next_us, until_us;
} MenuRejoin;

enum { GK_ESCAPE = 1, GK_ENTER = 2, GK_UP = 4, GK_DOWN = 8 };

/* The menus' frame counter (Ctrl+F): the frames counted over at least 0.5 s, their number a second rounded to the
   nearest, written with the OSC's SystemFont at its own measured width and height from the top left corner of the
   menus' space; Ctrl+F again hides it and starts the count again. */
typedef struct MenuFrameRate {
    int on, frames, fps;
    float t;
    uint64_t last;
} MenuFrameRate;

/* main.c: the program's start, its frame and the log */
extern const Menu *g_menu;
void log_line(const char *text);
void log_hold(void);
void log_release(void);

/* main_draw.c: the menus' drawing and hit tests */
void gizmo_box(const Gizmo *gizmo, int *w, int *h);
int skip_gizmo(const Gizmo *gizmo);
int text_box(const Gizmo *gizmo);
extern int g_menu_tick;
extern int g_nav_child;
void set_branch(int *branch, int next);
int monitor_button(const char *kind);
int spinner_gizmo(const char *kind);
int static_picture(const char *kind);
int pressable(const Gizmo *g);
extern Gizmo g_cam_gizmo[RACE_CAM_GROUPS];
extern int g_cam_x, g_cam_y, g_cam_step;
int cam_button_at(int x, int y);
void draw_cam_buttons(int cursor_x, int cursor_y);
extern ButtonImages g_img;
extern char g_tip_font[48];
void draw_gizmo(const Gizmo *gizmo, int cursor_x, int cursor_y, int selected);
int navbar_sliding(void);
void navbar_place(Layer *layer, int branch);
void draw_tabs(const Layer *layer, int branch, int cursor_x, int cursor_y);
int hit_box(const Gizmo *g, int x, int y, int *w, int *h);
const Gizmo *hit_gizmo(const Layer *layer, const Page *page, int x, int y, int *w, int *h, int skip_index);
int navbar_at(const Layer *layer, int x, int y);
int layer_gizmo_at(const Layer *layer, int x, int y);
const Gizmo *sounding_gizmo(const Layer *layer, const Page *page, int x, int y, int sound);
const Gizmo *list_near(const Layer *layer, const Page *page, int x, int y, int *h);
const Gizmo *hover_widget(const Layer *layer, const Page *page, int x, int y);
const char *hover_tooltip(const Layer *layer, const Page *page, int x, int y);
void draw_help_gizmos(const Layer *layer, const Page *page, const Gizmo *hovered);
const Tab *hit_tab(const Layer *layer, int branch, int x, int y);
void show_message(const char *line1, const char *line2);
int race_load_screen(const char *gdb, const char *veh, const RaceWeekend *weekend);
void replay_notice(const char *text);

/* main_drive_tests.c: the test words that drive */
void hold_key(HoldKey *k, float value, float dt, int *tap, int *page_step, int dir);
int hud_camera_ok(void);
extern int g_hudtest;
extern int g_pittest_page;
extern int g_fxdrive;
void fxdrive_step(RaceInput *in);
extern int g_limitdrive, g_limitdrive_slot;
extern int g_putwp;
extern float g_putwp_t;
void putwp_step(void);
void limitdrive_step(RaceInput *in);
extern int g_gearlog, g_gearlog_steps;
extern int g_mirroradj;
void gearlog_frame(const ControlState *cs, int steps_before);
extern int g_walldrive;
extern float g_wallthrottle;
extern float g_soundrec_s;
extern char g_rec_name[64];
extern float g_rec_t0, g_rec_t1;
extern int g_rec_w, g_rec_h, g_rec_done, g_rec_quit, g_rec_chunk, g_rec_step;
extern float g_sky_from, g_sky_args[4];
extern int g_testpriv;
void rec_frame(void);
extern int g_conehit;
extern int g_partlog;
extern int g_hublog;
extern int g_camfix;
extern int g_camfix_now;
extern CameraSequence g_camseq;
extern int g_hubwatch;
void hubwatch_step(void);
void hublog_step(void);
void walldrive_step(RaceInput *in);
extern int g_roam;
void roam_step(RaceInput *in);
extern int g_geardrive;
extern float g_mppilot;
extern int g_mppilot_slot;
extern char g_mpjoin_veh[64];
void geardrive_step(RaceInput *in);
extern int g_ffbdrive;
void ffbdrive_step(RaceInput *in);
extern float g_pitdrive_back, g_pitdrive_side, g_pitdrive_goal;
extern int g_pitdrive_stopgo;
extern float g_mppitswap_t;
extern int g_mppitswap_on;
extern float g_fuelat_t, g_fuelat_l, g_fuelat_t2, g_fuelat_seen;
void fuelat_step(void);
void pitdrive_step(RaceInput *in);
extern float g_lf_back, g_lf_gap, g_lf_entry;
void lanefollow_step(RaceInput *in);
void hudtest_step(HudInput *hi, RaceInput *in);
void replay_keys(unsigned b);
void studio_keys(void);
extern int g_replaytest, g_replaycost;
extern int g_piecelog;
extern int g_studiotest;
extern uint64_t g_rt_t0;
void replaytest_log(const char *what);
void replaytest_step(void);
extern float g_srp_at, g_srp_from, g_srp_green;
extern int g_srp_n, g_srp_stage, g_srp_done, g_srp_cmd, g_srp_pause_n, g_srp_wait;
void softreplay_frame(void);
extern int g_drive_paused;
extern int g_off_drive;
extern int g_par_mode;
extern int g_par_drawn;
extern float g_step_cost_us;
extern int g_catch_limited, g_catch_off, g_slow_frames;
void tyre_lanes_set(void);

/* main_perf.c: the performance lines, the frame's clock */
extern int g_draw_slow_us, g_swap_slow_us;
extern int g_swap_serial;
extern PerfSpan g_pspan;
void perf_take(int place);
void perf_place_line(char *out, size_t cap, int place, int frames, uint64_t real_us, uint64_t worst_us,
                     uint64_t steps_us, const char *draw_label, uint64_t draw_us, uint64_t swap_us);
void fps_text(void);
extern int g_fixed_steps;
extern int g_nopad;
extern int g_porttexts;
extern int g_clocktest;
extern int g_clock_steps;
void clocktest_frame(void);
int frame_clock(float scale, uint64_t *real_now, float *frame_s, float *game_s, float *left);
void step_cost(uint64_t us, int steps);
extern int g_leave_mem_frames;
extern uint64_t g_menu_steps_us, g_menu_swap_us;
void menu_perf_frame(uint64_t work_us);
extern MenuFrameRate g_mfps;
void menu_fps_toggle(void);
void menu_fps_frame(void);

/* main_drive.c: the commands, the car's inputs, the driving's frame */
extern const char *g_shot_root;
extern int g_mp_rules;
extern float g_mp_editgrid;
extern float g_shot_every;
#define SHOT_AT_MAX 8
extern float g_shot_at[SHOT_AT_MAX];
extern int g_shot_at_n;
#define SHOT_STALE_MAX 4
extern float g_shot_stale[SHOT_STALE_MAX];
extern int g_shot_stale_n;
void main_commands(const ControlState *cs);
void monitor_commands(const ControlState *cs);
extern MenuMap g_menu_map;
void menu_view(void);
int mouse_frame(int *cursor_x, int *cursor_y, int *wheel, unsigned *held_now);
int focus_frame(void);
extern int g_padlog, g_pad_was;
void drive_frame(const PlatPad *pad);
void exit_menu_frame(const PlatPad *pad);

/* main_cmdtest.c: the commands' test words */
extern int g_menushot_n, g_menushot_done;
extern char g_vehs[256];
extern int g_vehstep;
extern char g_test_skin[64];
void vehs_frame(int frame);
void menushots_frame(int frame);
extern int g_shot_log_only;
void raceshots_frame(void);
void cmdt_read(const char *text);
void crewpics_frame(void);
void cmdtest_frame(void);
void cmdtest_log(const ControlState *cs);
void bindwatch_log(const ControlState *cs, const char *where);
void cmdtest_state(float scale, int steps);
void step_commands(RaceInput *in, int steps, float scale);
void step_commands_reset(void);

/* main_mp.c: the multiplayer's menus */
void net_profile_dir(char *out, size_t cap);
int dl_settle(void);
int dl_pending(void);
int dl_refused(char *why, size_t cap);
void srvcopy_menus(const char *root);
void dl_session(void);
extern DownloadProbe g_probe;
void dlbox_answer(int yes);
void dlbox_draw(int cx, int cy);
void dlbox_input(unsigned pressed, int click, int cx, int cy);
void dlbox_probe(unsigned *pressed, unsigned *ptr_buttons, int *cx, int *cy, UiKeys *keys);
int mpcreate_page(void);
/* Whether a point is on a row of the creation page's boxes: a click there is theirs, never the page's. */
int mpcreate_box_at(int x, int y);
void mpcreate_boxes(int click, int cx, int cy);
void vote_replay_button(int click, int cx, int cy);
/* The start's band (~MP Ready Start): drawn over the monitor's pages where no game widget is; its READY button's press
   (1: the press was the button's, ready toggled) */
void ready_start_band(int cx, int cy);
int ready_start_band_press(int cx, int cy);
void mplobby_line(void);
extern float g_mpleavetrack, g_mpownlist;
extern int g_mpthenlist, g_mpthenlist_on;
extern UsedCarsTest g_mpu;
extern int g_mpreturns, g_mpreturn_n, g_mpreturn_in, g_mpret_st;
extern float g_mpleave_gap;
extern int g_mpboxtest;
int mpjoin_frame(int frame);

/* main_autotest.c: the test words' sequences */
extern int g_navtest;
extern char g_proftest_name[48];
extern char g_champ_season[64];
extern int g_sessiontest;
extern int g_uizone;
extern int g_feeltest;
extern char g_feeltest_only[48];
extern int g_matsurvey;
extern char g_matsurvey_only[64];
extern int g_partsurvey;
extern char g_partsurvey_only[64];
extern int g_parttest;
extern int g_carsurvey;
extern int g_soundsurvey;
extern char g_soundsurvey_only[48];
extern int g_upsurvey;
extern char g_upsurvey_only[48];
extern int g_tracksurvey;
extern char g_tracksurvey_only[256];
extern char g_upbuy_veh[96], g_upbuy_type[3][64];
extern int g_upbuy_level[3];
extern int g_modcheck;
extern char g_carsurvey_only[48];
extern int g_st_laps;
extern AutotestState g_auto;
extern MenuSequence g_seq;
void seq_menu_shot(void);
int seq_next(void);
extern int g_lcdtest;
void lcdtest_drive(HudInput *hi);
void autotest_ai(void);
extern int g_replayscan;
extern float g_wshot_t[WSHOT_MAX];
extern int g_wshot_n, g_wshot_done[WSHOT_PLACES], g_wshot_end, g_wshot_full, g_wshot_mon_frames;
extern float g_wstudio_at;
void autotest_log(void);
void mem_note(const char *what, size_t bytes, int kind);

/* main_autotest_read.c: the test words read */
void autotest_seed(void);
void test_word_name(char *s);
void autotest_read(void);

/* main_session.c: the texture cache's screen, the weekend, the kiosk, the dedicated server */
extern int g_tc_stop, g_tc_kill, g_tc_verify;
void texcache_kill(void);
int texcache_frame(void *ctx, const TexcacheProgress *p);
extern char g_delayed[MENU_NAME];
extern int g_kiosk_quick;
extern int g_kiosk_req;
extern int g_kiosk_music_held;
extern int g_kiosk_music;
void build_weekend(RaceWeekend *w);
void leave_session(void);
void kiosk_launch(void);
void kiosk_session_first(void);
void ded_test_step(void);
int mods_online(void);
extern MenuRejoin g_menu_rejoin;
int cartool_words(char *text, size_t cap, int n);
int kiosk_leave(void);
void goto_mode(const char *code, int mode, const char *page);

/* main_menu.c: the menus' input */
int run_code(Nav *nav, const char *code);
extern const Page *g_bare_page;
void enter_on_picture(const Page *page);
const Gizmo *bare_display(const Page *page);
void drone_pad_frame(PlatPad *pad);
void page_shown_check(void);
/* The menus read again (main.c menus_reload): what this file keeps of the old ones let go of. The keyboard is given
   back, the page shown next is new to its handlers (page_shown_check), no studio page stays bare, the game's mouse
   starts again and no button's frames play. */
void main_menu_forget(void);
void run_actions(Nav *nav, const Gizmo *g, int depth);
void press_gizmo(Nav *nav, const Gizmo *g, int depth);
void press_target(Nav *nav, int esc);
void press_enter_target(Nav *nav);
void press_tab(Nav *nav, const Layer *layer, int branch, const Tab *tab);
void press_branch(const Gizmo *g, int *branch);
void gear_list_keys(unsigned bits);
void game_pointer_off(void);
const Gizmo *page_tab(const Page *page, int dir);
const Gizmo *game_pointer(Nav *nav, const Layer *layer, const Page *page, int *branch, int x, int y, unsigned buttons,
                          int wheel);
extern UiKeys g_ui_keys;
void ui_keys_frame(void);
unsigned game_keys(void);
void tooltip_draw(void);
void menu_fps_draw(void);
void next_text_box(const Page *page);
void exit_menu_mouse(const char **labels);
int stick_rows(int stick, int ticks, int *accum);
void draw_page(Layer *layer, const Page *page, int cursor_x, int cursor_y, int branch);

/* main_theme.c: the menu themes' host */
extern Nav *g_th_nav;
int th_widget(const Gizmo *g, int *type, int *w, int *h, int *state);
void th_capture(const Gizmo *g);
int th_press(const Gizmo *g, int x, int y);
int th_list_select(const Gizmo *g, int row);
int th_branch(void);
void th_tab(int b, int index);
void th_back(void);
void th_code(const char *code);
int th_open(const char *page);
void th_exit(void);
int th_key_target(int esc);
const char *th_status(void);
void th_clear_status(void);
int th_download(char *text, size_t cap, char *yes, char *no, size_t bcap);
void th_download_answer(int yes);
void th_camera(int group);
void th_car_turn(int held, int x, int y);
void th_sound(const Gizmo *g, int click);
int th_page_tab(int dir);

/* main_menu_tests.c: the menus' test words */
void autotest_open_pages(const char *list);
int mpleavetrack_frame(Nav *nav);
int mp_box_key(Nav *nav, int esc);
void join_failure_log(void);
int mpused_frame(Nav *nav);
unsigned navtest_frame(Nav *nav, int *cursor_x, int *cursor_y, int *tap);
unsigned sessiontest_frame(int *cursor_x, int *cursor_y, int *tap);
