/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the race share and nothing else reads (race.h is the rest of the game's view): the session's
   state, the cameras', the replay's and the pits' types, and the functions one race file calls in another. The
   functions the game runs in its world pass stay between simeval.h and simeval_end.h in their own files. */
#pragma once

#include "plat.h" /* PLAT_THREAD_LOCAL */

#define LOCAL_CAMS 36 /* the four fixed names and 32 onboard (spec_cameras 1.2) */
#define TRACK_CAMS 128
#define CAM_PATH 20
#define SESSIONS 8

/* ---------- cameras: the vehicle's LocalCams and the track's TV cameras ---------- */

/* Views (spec_cameras.md): the vehicle's LocalCams (NOSECAM, COCKPIT, TVCOCKPIT, SWINGMAN, onboard list) and the
   track's camera set (TrackingCam and StaticCam of <track>.cam). */
enum { CAM_COCKPIT, CAM_NOSE, CAM_TV_COCKPIT, CAM_ONBOARD, CAM_SWINGMAN, CAM_TRACKSIDE };

typedef struct LocalCam {
    char name[24];
    float fov[2];
    float clip[2];
    float lod;     /* LODMultiplier */
    float pos[3];  /* PositionOffset: left, up, rear */
    float ori[3];  /* OrientationOffset: pitch, heading, bank (rad) */
    float rate[3]; /* OrientationRate, 1/s per axis; 0 freezes that angle (bank: kept level) */
    float radius;
    float radius_limits[2];
    float pitch_limits[2]; /* PitchLimits (degrees); have_pitch_limits 0: none in the file */
    int have_pitch_limits;
} LocalCam;

/* One vehicle's cameras: the .cam of its VEH (Cameras=) and the eye points of its cockpit info. */
typedef struct VehCams {
    char veh[PATH_CAP]; /* the .veh read, empty when none */
    LocalCam cam[LOCAL_CAMS];
    int count;
    float eyepoint[3], target[3], tv_offset[3];
    int has_target, has_eyepoint;
    /* g7 (spec_retros_cockpit 1.3, 1.4, 6): MirrorPos (Eyepoint + (0, -0.09, -0.95) without it), the mirror's plane made
       from them at the car's load, and CockpitVibrationMag (x 1e-4; 6e-7 without it). */
    float mirror_pos[3];
    int has_mirror;
    RvMirror mirror;
    float vib_mag;
} VehCams;

/* Track cameras. Position, ActivationLocation and ControlPoint are stored negated in the file (spec_cameras,
   conventions): the values here are world positions. */
typedef struct TrackCam {
    char name[24];
    int tracking;           /* TrackingCam; else StaticCam */
    float pos[3];
    float ori[3];           /* Orientation: pitch, heading, roll */
    float fov[2];           /* Fov=(horizontal, vertical); only the vertical is used */
    float clip[2];
    float lod;
    float act[3];
    float act_radius;
    float track_rate, move_rate;
    float offset[3];        /* PositionOffset, world axes, added to the aim point */
    int flags;              /* Flags1: 1 zoom with distance, 2 path paced by the car, 4 shake (static) */
    int groups;             /* Groups bit mask, 1 when absent */
    float path[CAM_PATH][3];
    int path_count;
    /* ListenerPos (lpos_set once read: the constructor's -FLT_MAX means none) and ListenerVol (1 without), read by both
       classes of trackside cameras and given to the sound each frame. */
    float lpos[3], lvol;
    int lpos_set;
    /* Live state */
    float now[3];           /* current position */
    float look[2];          /* current pitch, heading */
    float zoom;
    float shake_base[3];
    int shake_on;
} TrackCam;
extern const VehCams *g_vc;

#define g_eyepoint (g_vc->eyepoint)
#define g_cam_target (g_vc->target)
#define g_tv_offset (g_vc->tv_offset)

/* ---------- sessions ---------- */

enum { SES_TEST, SES_P1, SES_P2, SES_P3, SES_P4, SES_QUALIFY, SES_WARMUP, SES_RACE };

typedef struct Session {
    int kind;
    float seconds; /* 0 = open */
    int laps;
} Session;
#define CLK24(x) ((float)(x))
/* The seat and mirror adjustments of the player file (spec_commandes 8): Seat Adjustment Aft / Up and Mirror Adjustment
   Horizontal / Vertical, metres, held to the game's bounds [-0.1, 0.1]. Read when getting in, moved by the commands
   (the steps), handed back to the player file by race_commands_frame (main thread): dirty bit 1 the seat, 2 the mirror;
   the file written once the adjustment has stopped for half a second. */
#define SEAT_BOUND 0.1f
/* The tyres' sound of the car the player hears (sound_gear_owner). */
typedef struct TyreSoundOwner {
    float g[4], fmax[4], vc[4];
    int roll[4], skid[4];
    float pt[4][3]; /* the wheels' centres in the car's axes (the game's +0x2950: the physics wheel, its height live) */
    int pt_on;
} TyreSoundOwner;
/* The player's crash recovery (player_crash_recovery). */
typedef struct PlayerCrashRecovery {
    float t, flip_t, safe_pos[3], safe_ang[3];
    int safe_ok, fail_n;
    float rm_t, rm_ref[3]; /* Vehicle Removal: time stationary, the point it is measured from */
} PlayerCrashRecovery;

/* ---------- replay (spec_replay.md): the recorder's cars, and the cars at the replay time ---------- */

/* Slots of the recording: 0 the player, 1 + i AI car i. A file played back maps its slots onto the cars loaded for it
   (race_replay_map). Every AI car of the game's field (spec_nombre_adversaires 1). */
#define RP_CARS GAME_OPPONENTS_MAX

/* The safety car's slot in the replay (spec_replay 8.3: the game records it at 104 with its entry). */
#define RP_SC_SLOT (GAME_SLOTS - 1)

/* ---- ~Hub Damage (port.h, the port's: PORTING "The deformation's suspension and hub (port choice)") ----
   Each car's hubs as its physics left them (phys_take_hub), kept by time: the drawing reads the state at the time drawn
   (the steps' clock, or a replay's time: going back shows the hubs as they were), the replay records each change as the
   port's event (replay_hub) and its playback puts it back (an entry already kept is not added again). One history per
   car by its draw id (0 the player, 1 + i the AI car i, -2 the safety car: index id + 2). */
typedef struct HubEntry {
    float t;
    float shift[4][3], turn[4][2], set[4];
    unsigned semi; /* ~Part Half Torn Off: the pieces hanging (PhysHub.semi) */
    unsigned cut;  /* ~Part Torn Off By The Air: the halves torn off (PhysHub.cut) */
} HubEntry;

/* ---------- Race control: session phases, the start, pit lane rules and pit stops ---------- */

#define GREEN_DELAY 30.0f   /* non-race sessions go green 30 s in; they end 30 s + duration in */
#define PEN_MAX 6           /* the game's six entries of the score record (spec_penalites 1) */

/* The game's penalty types: 0 stop/go, 1 drive-through, 2 longest line. */
enum { PEN_STOP_GO, PEN_DRIVE_THROUGH, PEN_LONGEST_LINE };
enum { PIT_NONE, PIT_REQUESTED, PIT_APPROACH, PIT_SERVICE, PIT_LEAVING };
enum { START_STANDING, START_FORMATION, START_ROLLING, START_DEFAULT, START_FAST_ROLLING };
/* The player's penalties (spec_penalites 2): oldest first, each with its laps left to serve it and its seconds. */
typedef struct Penalty {
    int type, laps, secs;
} Penalty;
/* The pit worker of the player's stop (worker_place). */
typedef struct PitWorker {
    int side, state, hint;
    float clock, pos[3], rot[9];
} PitWorker;
/* The pit crew's state at the player's stop (crew_step). */
typedef struct PitCrewState {
    int shown, served, state, called, ended;
    float t0, car[12];
    float t_show, t_app;
    /* the stall's garage front for the animated crew (crew_front_fill), measured once a call: at the call front_at */
    float front[CREW_FRONT_N], front_at;
    int front_ok;
    float lane_edge; /* the fast lane's edge beside the stall (crew_lane_edge), measured with the front; < 0 unknown */
} PitCrewState;

/* Offsets of the car from a grid slot or pit box (forward is -z of the given yaw). */
typedef struct SlotOffset {
    float dist, along, across, dot;
    float dist3; /* the same in 3D (the grid's alignment and the false start) */
} SlotOffset;

/* ---------- Steward: incidents, local yellows, the full-course caution, blue flags (spec_drapeaux) ---------- Every
   0.07 s each car still in the race weighs in afresh (spec_commissaire 1), all speeds in m/s. Its speed along its
   waypoint is compared with a threshold: max(0.21 V, V - 60) on the track, V the line's profile speed there, weight 1
   (in the race's first 20 s of green, at most 4 (t - t_green) - 10); half the pit limit in the lane, weight 0.3; -1 at
   the stall, weight 0.05. Under it, with r = v / max(1, threshold) in [0, 1] and b = 1 - r^2: 0.3 w b on the road, 0.1
   w b more than 2 m off it, plus 0.1 b + 0.05 w (off the road 0.05 w) when the car is on its side or roof, its engine
   under 10 rad/s or a wheel gone; and the slow car shows a local yellow where it is. A car going backwards faster than
   5 m/s adds SpinRoad/OvalSeverity x w (x 0.67 off the road). With Flag Rules 2 in a race, the sum over the field above
   "Safety Car Thresh" x SafetyCarRoad/OvalMult brings out the full-course caution, except on the leader's last lap and
   in a timed race's last 2 s. Nothing is carried from one look to the next. */
enum { YEL_NONE, YEL_PENDING, YEL_CLOSED, YEL_LEAD, YEL_OPEN, YEL_LAST, YEL_RESTART };
#define SEV_CARS GAME_FIELD_MAX /* AI cars, the player last */

/* ---------- The pit menu of the MFD (spec_hud 8) ---------- 28 lines in the game's order, each shown when the HDV's
   [PITMENU] offers it. A line with one option is drawn but cannot be selected. Stop/go, tyres, driver and damage wrap
   round; fuel and the setup lines stop at their ends. */

enum {
    PL_STOPGO, PL_FUEL, PL_TIRES, PL_FTIRES, PL_RTIRES, PL_LTIRES, PL_RITIRES, PL_FL, PL_FR, PL_RL, PL_RR,
    PL_LFENDER, PL_RFENDER, PL_FWING, PL_RWING, PL_DRIVER, PL_WEDGE, PL_RADIATOR, PL_TRACKBAR,
    PL_PRESS, PL_RUBBER = PL_PRESS + 4, PL_DAMAGE = PL_RUBBER + 4, PL_COUNT
};

typedef struct PitLine {
    int visible, count, option, wrap;
    PhysSetting *set; /* setup lines: the garage setting the crew changes */
    /* The option on the car (the setup's, then what the last service set); a line Inc / Dec cannot move (the session's
       free settings, spec_stands 8.9). */
    int posed, locked;
} PitLine;
/* The server's weather given to the session (race_net_weather). */
typedef struct ServerWeather {
    int on, mode;
    unsigned seed;
    double start;
    float scale;
} ServerWeather;

/* ---------- the views: prepared, then drawn (simthread.h, "Simulation on several cores" in PORTING.md) ----------
   race_offscreen_prepare and race_draw_prepare read the race, the AI and the physics into g_dp (the cars to draw, the
   cameras, the instruments) while the steps do not run; race_offscreen_execute and race_draw_execute draw from g_dp, the
   models and the track alone, so that the next frame's steps may run beside them on another core. race_offscreen and
   race_draw do both at once, in the same order as before. */
typedef struct DrawCar {
    float pos[3], rot[9];
    SpinWheels wheels;
    char dir[PATH_CAP], paint[64];
    int ai, body, head, rain, reverse, parked, backfire, driver_out;
    unsigned gone; /* its pieces knocked off (PHYS_GONE_* bits) */
    float brake, steer;
    float disc_t[4]; /* its discs' temperatures, for their glow (spec_objets_etat 7) */
    float glow[4];   /* in a replay, the glows its compact state recorded (glow_on) */
    int glow_on;
} DrawCar;

/* A piece knocked off a car (its object, objects.c), as the frame draws it: its car (AI index, -1 ours, -2 the safety
   car), the car's model, the piece (PHYS_GONE_* bit), a shadow of its own, its pose. */
typedef struct DrawPiece {
    float pos[3], rot[9];
    int ai, body, bit, shadow;
    int half; /* ~Part Torn Off By The Air: the piece's half (1, 2) this object is, 0 the whole piece */
    unsigned gone; /* its car's pieces knocked off (~Part Needs A Support: what rested on them goes with their objects) */
} DrawPiece;
/* An AI car's livery for its pieces (the car itself may be out of the frame's list). */
typedef struct DrawLivery {
    char dir[PATH_CAP], paint[64];
    int ok;
} DrawLivery;
/* The pieces drawn this frame (capture_pieces). */
typedef struct DrawnPieces {
    /* The cars, read once per frame: the same for every view (spec_perf 3.1). */
    int ncars, car_room;
    DrawCar *car;      /* car_room of them: grown to the session's field (capture_cars) */
    int sc_on, sc_body;
    int sc_warn;       /* its warning lights: it leads (spec_circuits 11.3) */
    float sc_pos[3], sc_rot[9], sc_disc[4];
    SpinWheels sc_wheels;
    float sc_steer;    /* its steering command, what turns its steering wheel (spec_cameras 5.1.2) */
    char sc_dir[PATH_CAP], sc_paint[64];
    /* The pieces knocked off (piece_room of them, grown), the AI cars' liveries for them (lv_room). */
    int npieces, piece_room, lv_room;
    DrawPiece *piece;
    DrawLivery *lv;
    unsigned player_gone, sc_gone;
    int player_vis, player_watched;
    float player_pos[3], player_rot[9];
    SpinWheels player_wheels;
    SpinCarState player_state;
    /* race_offscreen's part: the instruments' picture, the rear view. */
    int instr, inside, mirror;
    GlTarget *mirror_t;
    float mirror_eye[3], mirror_target[3], mirror_up[3], mirror_lens[4];
    /* g7: the watched car's display mode (spec_retros_cockpit 3: 0 outside, 1 cockpit, 2 TV cockpit, 3 nosecam), the
       followed AI car (-1 the player's), the main view drawn with the rear view's switches (looking back), and the
       virtual mirrors to draw over the picture (their Rearview; 0 none). */
    int disp_mode, watch_ai, look_rear, vmirror;
    /* race_draw's part: the view, its lens, the monitor's watched car; shadows_done: the frame's shadow maps are made
       for this view (shadow_maps_exec). */
    int view, attached, cockpit_view, have_up, mon_watch, mon_cockpit, shadows_done;
    float speed; /* the followed car's speed (m/s): the drops on the screen (sky.h) */
    float x, y, w, h, eye[3], target[3], up[3], lens[2], range[2];
    /* The box outline of the frame (spec_stands 8.7): its four segments' ends, its colour. */
    int outline_on;
    float outline[8][3], outline_rgb[3];
} DrawnPieces;

/* One picture of the main view (main_views, below): its rectangle (x, y, w, h), its target and its up (have_up 0:
   level with the horizon); the eye is g_dp's. */
typedef struct MainView {
    float rect[4], target[3], up[3];
    int have_up;
} MainView;

/* Escape in the car (spec_menus_seance_options 2.9). Exit Confirmation (0 none, 1 races only, 2 always): with it, a
   small menu (the session paused) instead of the monitor at once; none in a race the player has finished. */
enum { EXIT_TO_MONITOR, EXIT_RESTART, EXIT_REPLAY, EXIT_CANCEL };

/* race.c: the race. */
extern int g_active;
extern int g_driving;
extern int g_no_player;
extern int g_spawn_pit;
extern int g_spawn_spot;
extern int g_watch;
extern int g_monitor;
extern float g_look_yaw, g_look_pitch;
extern float g_glance[3], g_look_cmd[6];
extern float g_eye[3];
extern int g_eye_valid;
extern float g_swing_yaw;
extern float g_pos[3];
extern float g_rot[9];
extern char g_race_status[640];
extern char g_message[96];
extern float g_message_time;
extern VehCams g_vc_player, g_vc_watch;
extern TrackCam g_tcam[TRACK_CAMS];
extern int g_tcam_count, g_tcam_tracking;
extern int g_tcam_cur;
extern const TrackCam *g_view_tc;
extern float g_tc_t;
extern int g_tc_dir, g_tc_path_init, g_tc_reset;
extern int g_tmode, g_tmask;
extern int g_tcycle_laps;
extern int g_spectator, g_spec_presses, g_spec_pending;
extern int g_drone;
extern float g_dv_eye[3], g_dv_target[3], g_dv_up[3], g_dv_vel[3], g_dv_fov, g_drone_vel[3];
extern uint64_t g_dv_us;
extern int g_dv_ok;
extern int g_net_mode, g_net_must_stop, g_net_forced_view, g_net_ai;
int pl_ai(void);
extern float g_swing_pitch;
extern int g_camera;
extern int g_cam_held;
extern int g_vcam;
extern int g_drive_k;
extern int g_onboard;
extern float g_lc_ang[3];
extern int g_lc_valid;
extern int g_rear_look;
extern float g_steer_input;
extern int g_last_follow;
extern float g_fvel[3];
extern RvVibration g_vib;
extern float g_frame_time, g_vib_world[3], g_vib_local[3], g_vib_rot[3];
float smooth_angle(float cur, float target, float rate, float dt);
extern const char *const k_session_names[8];
extern Session g_sessions[SESSIONS];
extern int g_session_count, g_session;
extern double g_clock;
extern int g_over;
extern int g_checkered;
extern RaceWeekend g_weekend;
extern int g_sim_done;
extern int g_left_garage;
extern float g_time_scale;
extern int g_paused;
extern float g_time_acc;
extern int g_hw_plugins;
extern int g_arcade;
extern int g_exit_menu, g_exit_sel;
extern void (*g_next_hook)(int from_kind, int to_kind);
extern void (*g_start_hook)(int kind, int grid);
extern void (*g_close_hook)(int kind, int laps, float best);
extern void (*g_restart_hook)(void);
extern float g_drive_own, g_drive_other;
extern int g_timed_laps;
extern float g_timed_T[32];
extern int g_timed_k[32], g_timed_n;
extern float g_weekend_m;
extern char g_restart_note[64];
extern int g_grid_slot0;
extern char g_player_veh_path[PATH_CAP];
extern int g_temp_body;
void start_field(int on_grid);
extern int g_lap;
extern float g_lap_start;
extern int g_s1_seen;
extern AiScore g_pl_score;
extern float g_last_lap, g_best_lap;
extern float g_sector[2];
extern int g_cur_sector;
extern float g_split_now[3], g_best_split[3], g_prev_best, g_line_clock;
extern int g_zone_dent[8];
extern int g_wing_gone[2];
extern int g_in_pits;
extern int g_race_started;
extern char g_pit_group[64];
extern int g_limiter;
extern int g_limiter_hint;
extern int g_horn;
extern float g_seat[2], g_mir_adj[2];
extern int g_seat_dirty, g_seat_unsaved, g_seat_quiet;
extern int g_rearview_set, g_mirror_clear;
extern int g_drive_watch, g_cc_armed;
extern int g_swing_set;
extern float g_swing_ori[2], g_swing_r;
extern int g_free;
extern float g_free_ang[3], g_free_spd[3], g_free_off[3], g_free_zoom, g_cam_move[3];
extern int g_headlights;
extern float g_dark_acc, g_dark_t;
extern int g_dark_was, g_auto_lights;
extern int g_trig_step;
extern float g_view_eye[3], g_view_target[3], g_view_up[3];
extern int g_view_valid;
extern float g_mass;
extern int g_sound_gear, g_sound_gear_car;
void sound_gear_owner(int car, int gear);
extern TyreSoundOwner g_snd_tyre;
extern int g_sound_start;
extern float g_hit_j;
extern int g_hit_kind;
extern float g_hit_pt[3];
extern int g_green_said;
extern float g_downshift_time;
extern char g_msg_notes[2048];
extern int g_msg_notes_len;
void say(const char *text);
unsigned chat_color(const char *line);
void learn_event(int what, float value);
extern float g_ai_due;
extern unsigned g_ctl_word;
extern float g_ctl_next;
extern int g_ai_stops;
extern char g_ai_shown[48];
extern char g_ai_notes[1024];
extern int g_ai_notes_len;
extern float g_ai_log_next;
extern int g_pit_ai_stop;
extern float g_mon_t0;
float pl_throttle(void);
float pl_brake(void);
extern int g_ns_n, g_ns_kind[8], g_ns_laps[8];
extern float g_ns_secs[8];
void build_sessions(const RaceWeekend *w);
const Session *session(void);
void refresh_pose(void);
void place_of(const float pos[3], const float rot[9], float x[3]);
void player_place(float x[3]);
int player_score(AiScore *o);
extern PlayerCrashRecovery g_crash;
void crash_reset(void);
extern int g_rp_player_slot;
extern int g_rp_ai_slot[RP_CARS];
extern int g_rp_mapped;
extern double g_fx_rp_t;
extern unsigned char g_fx_rp_state[RP_CARS + 1][VFX_STATE], g_fx_rp_on[RP_CARS + 1];
extern double g_fx_net_t;
extern unsigned char g_fx_net_state[VFX_CARS][VFX_STATE], g_fx_net_on[VFX_CARS];
extern int g_rp_said;
extern int g_rp_instant;
extern int g_rp_saved_cam[6];
extern int g_rp_saved_watch, g_rp_saved_free;
extern int g_rp_saved_drone;
extern int g_rp_replay_mode;
extern float g_rp_impact;
extern double g_rp_obj_t;
extern double g_rp_live;
extern int g_rp_monitor_req;
extern float g_obj_acc;
extern float g_ai_mass[RP_CARS];
extern const float *g_x_eye, *g_x_target;
int label_project(const float p[3], float w, float h, float *sx, float *sy);

/* race_cameras.c: the cameras. */
const LocalCam *local_cam(const char *name);
int onboard_count(void);
const LocalCam *onboard_cam(int index);
extern PLAT_THREAD_LOCAL char g_veh_value[96]; /* veh_value's answer, the calling thread's */
void veh_value(const char *veh_path, const char *key);
void load_vehicle_cams(VehCams *vc, const char *veh_path, int ai);
void load_cameras(const char *gdb_path, const char *veh_path);
float attached_vfov(const float fov[2]);
void apply_starting_view(void);
void swingman_step(float dt);
void follow_set(int monitor);
void cam_point(const float local[3], float out[3]);
void cam_dir(const float local[3], float out[3]);
void tcam_activate(int i);
void trackside_view(float *eye, float *target, float *fov);
int view_cam(void);
int head_now(int cam, float dp[3], float dr[3]);
const LocalCam *attached_cam(int cam);
float vehicle_cam_far(const LocalCam *c);
void attached_view(int cam, float eye[3], float target[3], float up[3]);
void set_vehicle_view(int cam);
void free_view_set(int on);
void leave_spectator(void);
int drone_on(void);
void press_drone(void);
void press_driving(void);
void press_onboard(void);
void press_swingman(void);
void press_spectator(void);
void press_tracking(void);
void enter_trackside(void);
void reset_timing(void);
void cameras_step(float dt, float real);
void cameras_pending(float dt);
void cameras_replay_pending(double before);
float follow_lead(void);
void cameras_frame(void);
extern float g_rp_frame_lead;
float rp_frame_time(int steps);
void view_vehicle(int dir, int *watch);
float swing_radius(const LocalCam *c);
void camlog_frame(float w, float h);
extern float g_test_look[2];
extern int g_test_look_on;
extern float g_test_view[6];
extern int g_test_view_on;
extern float g_test_view_near;
extern int g_campath_n;
float campath_view(double t, float eye[3], float target[3]);
void view_planes_said(void);
void camera_change(void);
void swingman_adjust(const unsigned char *on, float dt);
void free_view_frame(const RaceInput *in, float dt);

/* race_replay.c: the replay. */
int rp_on(void);
int rp_slot(int ai);
int rp_view(int ai, ReplayView *v);
void rp_wheels(const ReplayView *v, float steer[4], float roll[4], float offset[4][3]);
extern float g_shown_lead;
extern int g_showlog;
extern int g_camlog, g_cam_thumbs;
int car_ai_rival(int i, float pos[3], float rot[9], float vel[3]);
void car_ai_wheels(int i, float steer[4], float roll[4], float offset[4][3]);
void car_ai_spin(int i, SpinWheels *w);
float car_ai_brake(int i);
float car_ai_steer_input(int i);
int car_ai_parked(int i);
extern int g_session_tod_min;
int rp_rec_slot(int car);
int rp_car(int slot, ReplayCar *c);
void other_sound_load(int ai, const char *veh_file);
void other_sound_prepare(int ai, const char *veh_file);
void field_sounds_prepare(void);
void rp_begin(void);
void rp_cross(int vslot, int point, double et, float into, int lap);
void rp_pass(void);
extern double g_rp_wx_t;
extern int g_rp_sky_said;
extern int g_rp_dent[RP_CARS + 1][8];
int rp_rec_live(void);
void rp_vehicle_sound(int car, int id, int prio, float vol, float pitch);
void rp_storm(int kind, float value);
void rp_weather_record(void);
const HubEntry *hub_hist_at(int car, float t);
void hubs_now(void);
unsigned hub_hist_cut_by(int car, float t);
void hub_draw(int car, SpinWheels *wh, int fold);
void dents_clear(void);
/* The port's soft pieces (~Soft Pieces): each car drawn, its pose at the time drawn, its pieces hanging (its history)
   and knocked off. */
void car_ai_pose(int i, float pos[3], float rot[9]);
void player_shown(float pos[3], float rot[9]);
void dents_frame(void);
void rp_end(void);
extern float g_fpos[3], g_frot[9], g_fspeed;
extern int g_follow_ai;
extern int g_monitor_seen;
extern int g_cam_now;
extern float g_cam_pending, g_cam_lead;
extern int g_test_watch;
void rp_instant_end(void);
void dents_take(void);
void rp_file_step(float dt);
int rp_monitor_frame(float dt);
void rp_instant_step(const RaceInput *in, float dt);

/* race_start.c: the start. */
/* Other cars share this GEN. ai_start opens one garage each and puts them on the grid or in that garage. The car
   models and pits are then known: the pit boxes take their cars' maps. */
int stall_pit(void);
/* Session lengths (spec_seances 3.1): <Session>Duration in minutes and <Session>Laps by the rules' four levels (GDB,
   season, DefaultScoring, root); without the key 60, 60, 45, 45, 60 and 30 minutes, 12 laps in qualifying, no lap limit
   elsewhere. */
float scoring(const char *key, float fallback);
void player_removal(void);
extern int g_green;
extern float g_green_time;
extern int g_start_mode;
extern float g_formation_t0;
extern float g_lights_t0;
extern float g_green_at;
extern int g_left_slot;
extern NetControl g_nc;
extern int g_nc_on;
extern float g_still_since, g_roll_green;
extern int g_space, g_skip;
extern float g_skip_at, g_form_vf;
extern int g_recon;
extern float g_recon_t0, g_recon_end;
extern int g_done;
extern float g_speeding;
extern Penalty g_pen[PEN_MAX];
extern int g_pen_n;
extern float g_fines;
extern int g_pit_can_stop, g_pit_green, g_pit_stopped;
extern int g_pen_queued;
extern int g_pit_state;
extern float g_pit_request, g_pit_release, g_pit_fuel_t0, g_pit_fuel_from, g_pit_fuel_rate;
extern float g_pit_t0;
extern char g_pit_timer_text[200];
extern int g_pit_mask, g_pit_repair, g_pit_service, g_pit_stopgo;
extern float g_pit_repair_t, g_pit_repair_susp;
/* The GT set's damage crew's ends of a car (crew.h crew_job_ends) whose pieces knocked off or hanging are parts,
   (bits 2 and 3) those of them with a piece hanging (semi: to take off) and (bits 4 to 7, 8 to 11) the front's and the
   rear's rounds (crew_job_rounds), measured on its model (body: 0 the player's), for ~Pit Crew Sets The Minimum Stop
   from the simulation's step (race_capture.c). */
int crew_car_ends(int body, unsigned parts, unsigned semi);
extern int g_pit_kept;
extern float g_pit_kept_t0;
extern int g_pit_repaired;
extern int g_pl_approach;
extern int g_pit_arrived;
extern int g_garage4;
extern int g_pit_mark, g_pit_wp;
extern float g_pit_wp_at[3];
extern PitWorker g_worker;
extern PitCrewState g_crew;
extern int g_crew_kinds_said;
void crew_show(void);
void crew_placed(void);
void crew_session_start(void);
extern int g_pit_tire_lines;
extern float g_pit_tire_end, g_pit_lift[4];
extern float g_pit_fuel_to;
extern int g_ready_said;
extern float g_lap_fuel, g_fuel_per_lap;
float frand(void);
int flag_rules(void);
void slot_offset(const float pos[3], float yaw, SlotOffset *o);
int start_mode(void);
int start_loc(void);
int lights_count(void);
extern int g_walk_cam;
void phase_engines(void);
void start_lights(void);
extern int g_finish_status, g_dnf_why;
extern float g_finish_t;
extern int g_wheel_lost;
extern float g_monitor_at;
extern int g_after_end;
const char *pen_name(int type);
int pen_count(int type);
void pen_log(const char *what);
void give_penalty(const char *why, int type, int secs, int laps_off);
void pen_serve(int type);
int pen_first_secs(int type);
void warn(const char *why);
void car_done(int status, const char *text);
void take_flag(const char *text);
extern int g_cls_on, g_cls_state, g_cls_laps, g_cls_count, g_cls_mark, g_cls_seen, g_cls_banner, ov_after;
void ov_reset(void);
void ov_post(int id);
extern float g_mon_lb, g_mon_lb_to, g_mon_lb_rate;
void gap_reset(void);
void gap_poll(void);
void ov_laps(void);
void ov_step(float dt);
void disqualify(const char *why);
void disqualify_said(const char *reason);
void fine(const char *why, float credits);
void go_green(void);
void form_lights(void);
float recon_option(const char *key, float def);
extern char g_recon_text[64];
void girls_remove(void);
int walkthrough(void);
extern char g_cin_gdb[PATH_CAP], g_cin_veh[PATH_CAP];
extern int g_walk_on, g_walk_cam, g_girls_on;
extern float g_walk_t0, g_walk_end, g_cin_dt;
void phase2_session(void);
void start_update(void);
extern int g_yel, g_yel_close, g_yel_freeze, g_yel_double, g_yel_n, g_yel_lap0, g_yel_lap_state, g_yel_extended;
extern int g_yel_leader_seen, g_extra_laps, g_yel_lead_laps;
extern float g_sev[SEV_CARS], g_local_d[SEV_CARS], g_local_until[SEV_CARS];
extern float g_sev_next, g_sev_sum;
extern int g_test_yellow;
extern int g_yel_forced;
extern int g_yel_thrown;
extern int g_pit_zone, g_yinfo_status;
extern int g_cut_on, g_cut_laps, g_cut_place, g_cut_branch, g_cuts;
extern float g_cut_t0, g_cut_time, g_cut_min;
extern float g_wrong;
extern float g_blue_t;
extern int g_blue_on, g_blue_car;
extern unsigned char g_blue_bits[(GAME_SLOTS + 7) / 8];
extern int g_lap_spoiled;
extern int g_ruletest, g_ruletest_step;
extern int g_exit_green;
extern float g_q_head_t, g_q_slow_t, g_q_g0, g_q_prev, g_q_remind_t, g_q_follow_t, g_q_pass_t;
extern int g_q_follow, g_q_said, g_q_judged, g_q_followable, g_q_green_f;
extern float g_q_announce_t;
extern unsigned g_q_warns, g_q_warns_prev;

/* race_stewards.c: the stewards. */
void queue_judge(float dt, int m);
void queue_green(void);
void steward_reset(void);
int laps_total(void);
int pits_closed_now(void);
int leader_laps(void);
int cautions_on(void);
void caution_start(void);
int caution_laps(int laps);
void headlights_command(void);
extern char g_light_notes[1024];
extern int g_light_notes_len;
int game_phase(void);
void speeding_judge(void);
void steward_update(float dt);
/* Flags shown to the player, with the caution's state as text. */
int local_yellow_at(float pd);
extern int g_dbg_no_time;
extern int g_simlog_every;
extern unsigned g_simlog_step;
extern char *g_simlog_buf;
extern size_t g_simlog_len, g_simlog_cap;
void closed_pit_served(void);

/* race_pits.c: the pits. */
/* ---------- The chat outside a network (spec_petits_systemes 2) ---------- A line "<the player's name>: <text>": the
   message centre at level 0, the replay, the results' stream (Chat), then the cars the AI drives (ai_chat: the
   learning's commands and the draws of a reply that goes nowhere). */
const char *player_driver_now(void);
int stop_state(void);
void stopgo_line(void);
void say_pit_speed_limit(void);
int pits_open_player(void);
void pit_object_in(void);
void pit_lane_in(void);
void pit_object_out(void);
void exit_under_red(void);
void pit_lane_out(void);
void worker_place(void);
void crew_step(float dt);
extern const int k_pl_wheels[PL_COUNT];
extern PitLine g_pl[PL_COUNT];
extern int g_cmp_hold[4];
extern char g_driver_name[4][64], g_driver_veh[64];
extern int g_driver_n, g_driver_cur, g_driver_changes;
extern int g_net_drivers, g_net_pit_driver, g_net_pit_swap;
extern double g_net_pit_at;
void drivers_read(const char *veh_path);
extern int g_stops_done;
void damage_line(void);
extern int g_lf_contacts;
int pitmenu(const char *key, int index, int def);
int relative_fuel(void);
float planned_fuel(int n);
void fuel_option_from(float litres);
float fuel_choice(void);
int pl_compound_of(int l, int k);
void menu_reset(void);
int next_pit_lap(void);
void pit_desc_ai(const AiPlayerStop *s);
extern float g_pit_hold[4], g_pit_down0[4];
extern int g_pit_one_lift;
void pit_windows(float out_up[4], float out_down[4], int lifted[4]);
int garage_left_of(const float spos[3], float syaw, const float g[3]);
int crew_stock_of(int model_kind, int ai);
void crew_stop_hook(AiStopTimes *t);
void service_repair(void);
void service_done(void);
void pit_service_view(AiPlayerService *s);
void pit_timer_say(void);
extern int g_pit_short_said;
void pit_request_command(void);
void pit_update(const RaceInput *in, float dt);

/* race_session.c: a session started and stopped. */
float failure_scale(void);
void pitboxes_update(void);
void push_race_control(void);
/* The reconnaissance laps (spec_formation 3.2; phases 0 and 1): a race whose Reconnaissance (PLR, by mode, 0 to 12:
   only its being set counts) is set starts with the field in its garages and its pit exit red; at 30 s the exit opens
   (phase 1), and Recon Pit Open seconds later it is red again; Recon Pit Closed seconds after that the start procedure
   runs as without them (race_procedure_begin). With Recon Timer (1): "Time until pit closes: mm:ss" while the exit is
   open, then "mm:ss", the time left; the timer's text is taken off as the exit closes and at the end. No car is placed
   at the opening (the phase change places none in phase 1); the AI keeps its garage (its mode 0 holds it, the game sets
   no other in phase 1 save for a car reset then, a car the AI is given). */
void race_procedure_begin(void);
void procedure_go(void);
void exit_light_step(void);
void time_remaining(void);
int pit_exit_open(void);
void to_start(void);
extern int g_test_weather;
void start_session(int index);
extern float g_garage_depth;
extern unsigned g_crew_lv[CREW_LIVERY_SLOTS];
void crew_liveries(void);
void place_on_grid(void);
void body_reset(const char *why);
void session_clock(float dt);
void step_field(float dt);
void glance_step(float dt);

/* race_weather.c: the weather of the session. */
int fx_car_of_slot(int slot);
void weather_seed_replayed(const unsigned char *p, int size);
float formation_vf(void);
int weather_option(void);
extern ServerWeather g_net_wx;
extern int g_wx_asked;
void weather_session_restart(void);
void water_car_wheels_add(int car, float dt);
void weather_step(float dt);
void snd_tyre_take(const PhysFx *fx);
void fx_player(float dt);
void fx_record(void);
void fx_frame(float dt, double t);
void fx_replay(float dt);
extern unsigned g_serial;
extern int g_session_how, g_next_how;

/* race_results.c: the laps and the timing, the penalties' lines, the standings, the results' file, the session's end and the next session. */
void results_field(void);
void session_close(void);
void restart_race(void);
void results_open(void);
int ini_int(const char *path, const char *key, int fallback);
void ruletest_step(void);
extern double g_obj_call_t0;
void timing(void);

/* race_sound.c: the track's objects and the incidents of each step, and the cars' sounds. */
void car_sound(float dt);
void objects_step(float dt);
void obj_tick_advance(float t_into_call);
void obj_tick_pass(float t_into_call);
void rp_objects_seek(double t);
int piece_source(int car, int type, int index, ObjPartMesh *out);
int piece_slot_car(int slot);
int hit_kind_of(int surface);
float hit_sound_j(const PhysImpact *im);
void incident(const PhysImpact *im, float heard[10]);
void rp_objects_step(float dt);
void fx_sounds(SoundCarState *s, int car);
void tyre_sound_at(int body, const float pos[3], const float rot[9], const float susp[4], const unsigned char *state,
                   int roll[4], int skid[4], float contact[4], float hard[4]);

/* race_control.c: who drives the cars. */
void ai_drop(void);
void ai_note(const char *text);
/* The rolling start's skip at its clock: with a [TELEPORT] 0, the player's car the AI's for 3 s (the switch's clock t +
   3, not Driver Hotswap Delay; a car the player drives with no switch waiting), then every car on its [TELEPORT] place
   at 0.75 Vf (ai_form_skip); a player's car not under the AI is placed here (not set on the ground). */
void ai_switch(void);
int aid_line_nearest(const float pos[3], int hint);
int aid_line_get(int index, PhysWaypoint *o);
void aid_context(void);
void ctl_second(void);
void hw_plugins_command(const unsigned char *on);
void car_commands(const RaceInput *in, float dt);
void looks_of(const RaceInput *in);
void toggle_mirror(void);
void commands_save(void);
void race_pass_input(void *ctx, float h, PhysInput *out);
void ai_steps(float dt);
void limiter_autopit(void);

/* race_capture.c: what the drawing takes of the simulation. */
void pylon_numbers_forget(void);
void ai_crews_reset(int walk);
void draw_posed(const float pos[3], const float rot[9], const SpinWheels *wheels, int ghost);
void select_visible(void);
extern DrawnPieces g_dp;
void publish(void);
extern unsigned g_dir_frame;
void director_frame(void);
void pylon_frame(void);
void capture_cars(void);
extern float g_cars_near;
void draw_ai_exec(int main_view);
extern int g_test_car_solo;
extern float g_car_solo_lod;
void draw_car_exec(void *ctx);
void draw_mirror_cars_exec(void *ctx);
void shadow_maps_exec(void);

/* race_draw.c: the frame's drawing. */
int main_views(MainView mv[3]);
void view_axes(const float eye[3], const float target[3], const float *up, float f[3], float r[3], float u[3]);
void view_draw(float x, float y, float w, float h, const float eye[3], const float target[3], const float *up);

/* race_net.c: the race under the multiplayer. */
void delayed_graphics_load(const char *when);
void net_follow(void);
/* A client's place in the queue as the server's race control gives it (protocol 24, net_follow_view): the car its
   driver follows (an AI index, -2 the safety car, sc_on then), his file and the first file's use; 0 none. */
struct AiQueueView;
int race_net_queue_view(struct AiQueueView *qv);
void net_host_rule(void);
