/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The track (track.h): the scene's state, the frame's steps (the session, the animation, the detail, the signals,
   the publication), the load and the unload, and the grid. The rest is in the track_*.c files, by system;
   track_internal.h is what they share. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "track_fx.h"
#include "track_motion.h"
#include "water.h"


#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

MeshReq *g_reqs;
int g_req_cap;
SurveyState g_survey;
Sounder g_sounder[SOUNDERS];
int g_sounder_count;
/* The actors' Dyn (+ 1, 0 none): TRACK_ACTOR_CREW, _LEFT, _RIGHT. g_actor_livery marks their generic materials' batches
   while they are adopted (Batch.livery). */
int g_actor[3], g_actor_livery;
/* Port tool "actorlivery=NAME,SLOT" (track_test_actor_livery): an actor's material taken as a generic one. */
char g_test_lv_mat[48];
int g_test_lv_slot = -1;
/* The grid hostesses (spec_mods_seuls 8): GRIDGIRLA, B, C and GGIRLSIGN's Dyn (+ 1, 0 none), each model's lowest
   vertex height, the sign's per-race maps (WCNUMBER, WCFLAG), the archives they are looked for in (the track's two,
   CDB.MAS, CMAPS.MAS) and the track's folder; g_sign_loading marks the sign's batches while it is adopted. */
int g_girl[4], g_sign_loading;
float g_girl_low[4];
unsigned g_sign_tex[2];
char g_girl_mas[4][PATH_CAP], g_girl_dir[PATH_CAP];
int g_girl_mas_n;
/* The pit crew's and lane worker's draws (port tool, "prof pitcrew:"): instances drawn, batches, triangles, time. */
unsigned g_actor_shown, g_actor_draws, g_actor_tris;
uint64_t g_actor_us;
/* The pit exit's objects (bit 0 XPITOUT, bit 1 the exit's light) and their places. */
int g_exit_have;
float g_exit_obj[2][3];
Dyn *g_dyn;
int g_dyn_count, g_dyn_cap;
int *g_dyn_batch;
static double g_anim_t;
/* The animation clock the drawing reads: g_anim_t as track_publish found it (the steps may run while the main thread
   draws, simthread.h). */
static double g_anim_draw;
CollInst *g_ci;
int g_ci_n, g_ci_cap;
double g_sg_x0, g_sg_sx, g_sg_z0, g_sg_sz;
unsigned g_sg_cut, g_sg_far; /* prof track: feelers cut, and those whose kept cut is not the nearest one */
BAnim *g_banim;
int g_banim_n, g_banim_cap;
Lamp *g_lamp;
int g_lamp_n, g_lamp_cap;
int g_lamp_want[2];
unsigned g_banim_steps, g_banim_drawn;
/* The reflection mappers (spec_scene_reflets 5.4, see rmap_resolve; their count, g_rmap_n, is track_groups.c's): the
   test word's mapper asked for (track_rmap_test). */
int g_rmap_test;
TrackCaster *g_tcast;
CastDraw *g_cdraw;
int g_tcast_n, g_tcast_cap, g_cdraw_n, g_cdraw_cap;
unsigned g_blot_tex[64];
char g_blot_name[64][64];
int g_blot_n;
float g_max_shadow_range;
float g_sky_fog_distance;                  /* SkyFogDistance=(d) of the scene (~Sky Fog Distance), 0 none */
OSet *g_oset;
int g_oset_n, g_oset_cap;
int *g_oset_cand;
int g_oset_cand_n, g_oset_cand_cap;
/* By instance (a number per Instance block): its group's first set (-1), the view it was last resolved in and the set
   whose list it took then. */
int *g_group_first, *g_group_pick;
unsigned *g_group_view;
int g_group_n;
unsigned g_omni_view = 1;
/* The lists of the Dyn instances in the view being drawn (by Dyn), made at draw_dyn. */
OmniList *g_dyn_list;
/* Counters of the frame (prof): draws lit by omni lights, their lights; lists made. */
unsigned g_omni_draws, g_omni_lights, g_omni_made;
/* The NIGHT_ materials' state (spec_eclairage 6): 1 day, 0 night, -1 not set since the session started. */
int g_night_mat = -1;
/* The night lamps' brightness: the sun's at the update before (spec 5: the game compares the frame's before). */
static float g_bright_lamp = 1.7320508f;
RecvMesh *g_recv_mesh;
RecvRange *g_recv_range;
int g_recv_mesh_n, g_recv_mesh_cap, g_recv_range_n, g_recv_range_cap;
Piece *g_piece;
int g_piece_count, g_piece_cap;
Range *g_vis;

/* Chunks (GL names by chunk), the CPU copy of their indices, and the per-frame index lists of merged draws (three,
   one per frame in flight, GPU-mapped memory read in place through one buffer object). */
unsigned *g_chunk_vbo, *g_chunk_ibo;
int g_chunk_count;
uint16_t *g_lot_idx;
uint16_t *g_run_mem[RUN_RING];
unsigned g_run_ibo;
unsigned g_run_frame = ~0u;
int g_run_slot, g_run_used, g_run_asked, g_run_asked_peak;
int g_run_room[RUN_RING];
/* (the visible stretches of a material: g_vis) */
/* Port tool (log): the chunks' figures checked at load (16-bit indices), and per frame the largest draw of the scene
   and this frame's list use. */
ChunkFigures g_ck;
unsigned g_run_peak, g_run_full, g_draw_imax, g_span_max;
uint64_t g_span_sum;
/* Port tool: the last main view drawn (eye, forward, up, vertical FOV, near, far, viewport). */
float g_dbg_view[14];
TMat *g_mats;
int g_mat_count, g_mat_cap;
TMatWet *g_mat_wet;
/* Maps of the animated sky stages (T0, T1) for the time of day, by material; 0 keeps the material's. */
unsigned *g_mat_frame[2];

Batch *g_batches;
int g_batch_count, g_batch_cap;
int *g_batch_slots;
int g_slot_cap; /* a power of two, at least twice the lots (spec_scene_reflets 10: no bound below the game's) */
int *g_order;
int g_order_start[ORD_COUNT + 1];

char (*g_tex_name)[72];
unsigned *g_tex;
int g_tex_count, g_tex_cap;

TriGrid g_ground, g_walls, g_trig;
/* The game's ground (hat.h, PORTING "Curved ground (the game's rule)"): the triangles of the scene's HATTarget meshes
   as the load meets them, then the ground hat_build makes of them. */
HatIn *g_hat_in;
int g_hat_in_n, g_hat_in_cap;
Hat g_hat;
int g_hat_dump;
/* Port: a new number each time the trigger grid is freed or built (track_triggers' cache). */
unsigned g_trig_gen;
size_t g_vertex_bytes;
int g_cur_trigger;
int g_cur_pit;
unsigned char g_pit_on[1 + PIT_KINDS * PIT_OBJ_PITS];
/* Pit boxes (spec_modeles_voiture 6.4.4): instance PITBOXnn present, material PITBOXnn drawn, by pit nn - 1. */
unsigned char g_box_inst[PIT_OBJ_PITS], g_box_mat[PIT_OBJ_PITS];

/* nn of a material named exactly PITBOXnn (without case), nn 01 to 52; 0 otherwise. */
int pitbox_material(const char *name) {
    int nn;
    if (strncasecmp(name, "PITBOX", 6) != 0 || !isdigit((unsigned char)name[6]) || !isdigit((unsigned char)name[7]) || name[8]) return 0;
    nn = (name[6] - '0') * 10 + (name[7] - '0');
    return nn >= 1 && nn <= PIT_OBJ_PITS ? nn : 0;
}
TrackTerrain g_ter[TER_MAX];
int g_ter_count;
TerrainMatch g_ter_match[TER_MATCH_MAX];
int g_ter_match_count;
/* The track's name for the TDF's IncludeTracks / ExcludeTracks: the GDB's head block. */
char g_gdb_name[64];
/* The adopted mesh's materials (as many as its file has, gmt.h): their terrain, grown to the largest mesh (adopt;
   tri_append_one reads the terrain of a primitive's material). */
uint8_t *g_cur_ter;
int g_ter_cap, g_cur_mats;

int mat_tables(int n) {
    if (n > g_ter_cap) {
        uint8_t *t = realloc(g_cur_ter, (size_t)n);
        if (!t) return 0;
        g_cur_ter = t;
        g_ter_cap = n;
    }
    return 1;
}

/* The grid (spec_nombre_adversaires 3.2, spec_placement 2.1): a table of startinggrid slots, at least 104 (g_grid_size,
   GRID_SLOTS at most), each slot where the [GRID] line of its GridIndex put it (a line without a GridIndex takes the
   next slot); g_grid_on marks a slot the file gives, g_grid_count is past the last one. */
float g_grid[GRID_SLOTS][4];
unsigned char g_grid_on[GRID_SLOTS];
int g_grid_count, g_grid_size, g_grid_at = -1;
/* [ALTGRID] (spec_nombre_adversaires 6.5): a second table of the same size, read the same way, all zero where the file
   gives nothing. While the session's start location is not 0 (track_set_start_loc), a slot that [GRID] gives is taken
   from it as it stands. */
float g_alt[GRID_SLOTS][4];
int g_alt_at = -1, g_alt_next;
int g_start_loc;
float g_teleport[GRID_SLOTS][4];
float g_aux[AUX_PLACES][4];
unsigned g_aux_given;
int g_aux_at = -1;
int g_teleport_count;
float g_pit[PIT_SLOTS][4], g_garage[PIT_SLOTS][GARAGE_SPOTS][4];
Wp *g_wp;
int g_wp_count, g_wp_cap;
float g_lap_len, g_lap_key; /* the lap the port uses; the AIW's lap_length (0 when the file has none) */
int g_pitlanes;            /* the AIW header's pitlanes (0 when absent): branch 2 counts as a lane only above 1 */
unsigned g_lines_serial;    /* a new number at each AIW read (track_lines_serial) */
int g_wp_open;
float g_wp_pos[3], g_wp_perp[3], g_wp_dry, g_wp_wet, g_wp_in, g_wp_out, g_wp_wl, g_wp_wr, g_wp_fl, g_wp_fr, g_wp_score;
float g_wp_cut_l, g_wp_cut_r; /* wp_dwidth third and fourth values ("cut left, cut right") */
float g_wp_coll_l, g_wp_coll_r; /* wp_dwidth first and second values ("collision left, collision right") */
float g_wp_normal[3];
float g_wp_glat, g_wp_galpha;
int g_wp_prev, g_wp_next, g_wp_link, g_wp_branch, g_wp_locked, g_wp_wpse, g_wp_bits;
float g_wp_span; /* the AIW header's waypointspan (m; 0 when absent): the editor's spacing of a path's points */
TrackAi g_ai = {0.8f, 1.0f, 1.2f, 0.1f, 1.0f, 4.5f, {1.0f, 1.0f, 0.9f}};
/* A location counts when its x or z, or any orientation angle, is non-zero (y alone does not). */
unsigned char g_pit_valid[PIT_SLOTS], g_garage_valid[PIT_SLOTS][GARAGE_SPOTS];
int g_pit_count;
int g_reverse_pits;
int g_race_laps;
float g_race_minutes;

GlviewScene g_scene;
float g_lens_fov, g_lens_near;
float g_lens_fov_x, g_lens_far, g_lod_mul = 1.0f; /* one-draw overrides set by track_set_mirror_lens */
float g_cam_up[3];
int g_cam_up_on;
static int g_sig_mode, g_sig_lit, g_sig_closed;
/* Auto Detail Framerate's factor f (spec_perf 2.5): it scales the main view's LODMultiplier and far plane and the
   number of visible cars, never the rear view. 1 while the key is 0. */
float g_detail_f = 1.0f;
static float g_frames[4];
static int g_frame_n;
/* The rear view of the next track_draw, then of the draw in progress: LOD x 0.5 fixed, no f, and the VisGroups
   bit 32 out of the run mask with Rearview Cull (spec_perf 1.2, 1.7). */
int g_mirror_next, g_in_mirror;
unsigned g_track_run_mask = ~0u;
/* The run mask's bits set by the session and by the day or the night (spec_circuits 1.6); all on at load. */
unsigned g_session_mask = ~0u, g_day_mask = ~0u;

/* The session's bits (VidMan::Restart): 64 on from qualifying on, 128 off in qualifying, 256 off in warm-up and race,
   4096 off in warm-up; the test day counts as practice. */
unsigned session_mask(int session) {
    unsigned m = ~0u;
    if (session < 0 || session > 7) return m & ~(64u | 128u | 256u);
    if (session <= 4) m &= ~64u;
    if (session == 5) m &= ~128u;
    if (session == 6 || session == 7) m &= ~256u;
    if (session == 6) m &= ~4096u;
    return m;
}

/* The session's time of day, the weather's (weather_day_hours: the session's start, the PLR's ...StartingTime or its
   GDB <Session>Start, 9:00 without, plus the session clock times the weather's time scale; spec_annexes_physique 6.4,
   spec_meteo 2.1): one clock for the sky, the light, the day and night VisGroups and the track's temperature. The game
   works the sun, the colours and the sky out at every frame (spec_meteo 0.3, 2.6): so does track_animate. */
static int g_tod_session = -1;
/* The GDB's values of the time of day, read once per track at the first use (gdb_load clears them): the four states'
   colours (the game's defaults without the keys), the blend's sun heights (SkyBlendSunAngles in degrees, else
   SkyBlendRange in sines, default -0.35 -0.05 0.05 0.35), the Latitude (radians; ok = 0 without a valid one) and the
   day of the year of RaceDate (the game's "March 21" without the key, spec_meteo 2.2): one date for the sky and the
   day / night VisGroups. */
TimeOfDay g_tod;
/* The sun's brightness: |directional colour| (0..1 a channel, sqrt 3 in full white; spec_meteo 2.3, the AI headlights). */
float g_bright = 1.7320508f;
/* The sine of the sun's true height at the hour last applied (tod_apply); 1 without a time of day (the game's day). */
float g_sun_sine = 1.0f;
/* The game's own ambient and sun at that hour (the GDB's, before ~Sky Scene Light; the journal's "light:" line). */
float g_lt_amb[3], g_lt_sun[3];
int g_lt_tod;

/* The journal's "light:" line (with the sky's, at every perf line): what the scene's light gives a white face of a
   material whose ambient and diffuse are 1, in the drawing's units (0..1, the game's sat() of its sum; the colours'
   luminance): the game's ambient and sun at the hour and the scene's as drawn; level ground in the sun (S sin h + A)
   and in the shade (A), their ratio and the ambient's share; a vertical face turned to the sun (S cos h + A) and one
   turned away (A); the angle from the sun within which a face is held at 1 (every face there looks the same); the
   ambient the clouds over the camera's sun gave back (~Sky Scene Light), the sun seen there, the clouds' cover, the
   wind; the lightmaps' fade (~Dynamic Shadows Fade Lightmaps), the cloud shadows and the tone mapping on or off. */
void light_line(char *out, size_t cap) {
    float A = light_luminance(g_scene.ambient), S = light_luminance(g_scene.light_color), h = g_sun_sine > 0.0f ? g_sun_sine : 0.0f;
    float ga = light_luminance(g_lt_amb), gs = light_luminance(g_lt_sun), ch = sqrtf(fmaxf(0.0f, 1.0f - h * h));
    float ground = fminf(1.0f, S * h + A), wall = fminf(1.0f, S * ch + A), held, back[3], seen = 1.0f, area = -1.0f, cover = 0.0f, wind = 0.0f, dl[8];
    size_t n;
    held = S > 1e-4f && (1.0f - A) / S < 1.0f ? acosf(fmaxf(-1.0f, (1.0f - A) / S)) * 57.29578f : 0.0f;
    memset(back, 0, sizeof(back));
    if (sky_enabled()) sky_light_parts(back, &seen, &area, &cover, &wind);
    snprintf(out, cap,
             "light: sun at %.1f deg; the game's ambient %.3f sun %.3f (%s), the scene's ambient %.3f %.3f %.3f (lum %.3f) sun %.3f %.3f %.3f "
             "(lum %.3f); level ground lit %.3f shade %.3f ratio %.2f, ambient share %.0f %%; wall to the sun %.3f away %.3f ratio %.2f; "
             "faces held at 1 within %.0f deg of the sun; ambient given back for the camera's clouds %.3f (sun seen %.2f, about %.2f, cover %.2f, wind %.1f m/s); "
             "lightmaps fade %.2f, cloud shadows %d, tone mapping %d",
             (double)(asinf(fminf(1.0f, fmaxf(-1.0f, g_sun_sine))) * 57.29578f), (double)ga, (double)gs, g_lt_tod ? "GDB hour" : "SCN",
             (double)g_scene.ambient[0], (double)g_scene.ambient[1], (double)g_scene.ambient[2], (double)A, (double)g_scene.light_color[0],
             (double)g_scene.light_color[1], (double)g_scene.light_color[2], (double)S, (double)ground, (double)A,
             (double)(A > 1e-4f ? ground / A : 0.0f), (double)(S * h + A > 1e-4f ? 100.0f * A / (S * h + A) : 100.0f), (double)wall, (double)A,
             (double)(A > 1e-4f ? wall / A : 0.0f), (double)held, (double)light_luminance(back), (double)seen, (double)area, (double)cover, (double)wind,
             (double)port_value(PORT_SHADOW_LIGHTMAPS), port_on(PORT_CLOUD_SHADOWS), port_on(PORT_TONE_MAPPING));
    /* ~Directional Light (sky.h sky_dir_light_info) */
    sky_dir_light_info(dl);
    n = strlen(out);
    if (port_on(PORT_DIRECTIONAL_LIGHT))
        snprintf(out + n, cap > n ? cap - n : 0,
                 "; directional light: ambient x %.2f, sun x %.2f (linear), sky up %.2f walls %.2f down %.2f (linear, level ground 1), "
                 "overcast %.2f, the sky's share of level ground's light %.0f %%",
                 (double)dl[0], (double)dl[1], (double)dl[2], (double)dl[3], (double)dl[4], (double)dl[5], (double)(100.0f * dl[6]));
}

/* Fog of the weather (spec_meteo 3.4): the SCN's planes (dry), the AIW's intermediate and deluge planes and densities,
   the intermediate level L. The AIW's IntermediateFogColor, RainyFogColor and RainyDarkness are read for the log and
   have no effect, as in 1.255 (spec_meteo 3.1). */
WeatherFog g_wfog;
SkyRec *g_srec;
int g_srec_n, g_srec_closes, g_sky_named;
SkyEntry g_skye[SKY_ENTRIES];
int g_skye_n, g_sky_box_rec = -1, g_sky_day_rec = -1;
SkyLive g_skyl[SKY_LIVE];
int g_skyl_n;
int *g_sky_list, g_sky_list_n;            /* the batches that follow the camera, by class then program */
int g_sky_mat_named, g_sky_mat = -1;      /* a material named SKY was read, and the first one's */
int g_dome_mat[4] = {-1, -1, -1, -1};     /* materials SUNRISE, DAY, SUNSET, NIGHT */
float g_sky_speed[2][2];                  /* scrolling of CLOUDSNY and CLOUDRNY: (u, v) per second */
double g_sky_t, g_sky_t_pub;              /* frame time summed since the load (steps, then as published) */
unsigned g_sky_pub, g_sky_done;           /* publications, and the last one the drawing took */
float g_sky_eye[3];
int g_sky_eye_set;
float g_sky_far_seen;                     /* the farthest sky vertex from where it is drawn about (log) */
unsigned g_sky_uploads, g_sky_uploaded_bytes; /* prof track: the sky's vertices sent again, and that work's time */
uint64_t g_sky_us;
int g_sky_said;                           /* clouds' lines said in this load (log) */
/* The light sky (~Light Sky, sky_atmosphere.c sky_lite_params): its program made at the load (g_lite_sky), the dome
   drawn by it in the view being drawn (g_lite_now: the game's dome pictures are then left out). */
int g_lite_sky, g_lite_now;
float g_sky_cam[3];                       /* the camera the sky is put over in this view (track_draw) */
static void tod_update(void) {
    fog_weather();
    /* The night lamps (spec_eclairage 5): the session's clock, the sun's brightness of the update before. */
    omni_night_step(g_anim_t, g_bright_lamp);
    track_set_time(weather_day_hours(), track_day_of_year());
    sky_publish();
    g_bright_lamp = g_bright;
}

/* Steps beside the drawing (simthread.h): the light, the fog and the sky the drawing reads are set at track_publish,
   from the weather as the last step left it (the same inputs as the last step's tod_update, whose result depends on
   nothing else); what the steps themselves read (track_brightness, track_light) follows every step as before. */
int g_tod_due;
TodOut g_tod_step;
static void tod_step(void);

void track_set_session(int session) {
    g_session_mask = session_mask(session);
    g_tod_session = session;
    /* A session starts (spec_eclairage 5, 6): the night lamps and the NIGHT_ materials take the sun's state at once. */
    omni_session_start(track_gdb_value("NightLightThreshold", 0.825f));
    g_night_mat = -1;
    sky_session();
    tod_update();
}

void track_set_daylight(int day) {
    g_day_mask = day ? ~1024u : ~512u;
}

void track_animate(float dt) {
    g_anim_t += dt;
    g_sky_t += dt; /* the clouds' scrolling and DAY's turn (spec_ciel 3.3, 4.3) */
    /* The light, the sky and the day / night VisGroups follow the weather's time of day at every frame (the game's Sky
       Update Frames only paces its static shadows, spec_meteo 2.3). */
    if (g_tod_session >= 0) {
        if (sim_parallel()) {
            tod_step();
        } else {
            tod_update();
            g_tod_due = 0;
        }
    }
}

/* ~Detail Distance (port.h) as a factor on the squared distance of every LOD test: 1 / D^2, 1 at the game's distances.
   Read when a track loads (detail_distance_read). */
static float g_detail_distance_bias = 1.0f;

static void detail_distance_read(void) {
    float d = port_value(PORT_DETAIL_DISTANCE);
    g_detail_distance_bias = d > 0.0f ? 1.0f / (d * d) : 1.0f;
    if (g_detail_distance_bias != 1.0f) {
        char line[96];
        snprintf(line, sizeof(line), "track: ~Detail Distance %.2f, the LOD distances of every view times it", (double)d);
        glview_log(line);
    }
}

/* Factor on the squared distance of a LOD test: 1 / m^2, m the view's multiplier, times ~Detail Distance's in every
   view. */
float track_lod_bias(void) {
    return (g_in_mirror ? g_lod_mul : g_lod_mul / (g_detail_f * g_detail_f)) * g_detail_distance_bias;
}

float track_detail_factor(void) {
    return g_detail_f;
}

static float g_detail_force;

void track_test_detail(float f) {
    g_detail_force = f;
}

/* "sunread=0" (track.h track_test_sun_read): 1 the cascades read (the default). */
int g_test_sun_read = 1;

void track_test_sun_read(int on) {
    g_test_sun_read = on;
}

/* Once per frame, the frame's duration: the mean M of the two middle values of the last four, the target 1 when
   F x M <= 1 (F = Auto Detail Framerate, frames per second), else max(0.5, 1 / (F x M)); f rises by
   M (|gap| + 0.01) 0.2 at most to the target, and falls by M (|gap| + 0.01) only when the gap is over 0.05. */
void track_detail_frame(float frame_dt) {
    float F = settings_value("Auto Detail Framerate", 0.0f), a[4], m, target, gap;
    int i, j, n;
    g_frames[g_frame_n & 3] = frame_dt;
    g_frame_n++;
    if (g_detail_force > 0.0f) {
        /* Test word detail=F (autotest.txt): f held, below the game's floor of 0.5 if asked (far plane checks). */
        g_detail_f = g_detail_force;
        return;
    }
    if (!(F > 0)) {
        g_detail_f = 1.0f;
        return;
    }
    n = g_frame_n < 4 ? g_frame_n : 4;
    for (i = 0; i < n; i++) a[i] = g_frames[i];
    for (i = 1; i < n; i++) {
        for (j = i; j > 0 && a[j - 1] > a[j]; j--) {
            float t = a[j];
            a[j] = a[j - 1];
            a[j - 1] = t;
        }
    }
    m = n >= 4 ? 0.5f * (a[1] + a[2]) : a[(n - 1) / 2];
    target = F * m <= 1.0f ? 1.0f : fmaxf(0.5f, 1.0f / (F * m));
    gap = target - g_detail_f;
    if (gap > 0) {
        g_detail_f += m * (gap + 0.01f) * 0.2f;
        if (g_detail_f > target) g_detail_f = target;
    } else if (-gap > 0.05f) {
        g_detail_f -= m * (-gap + 0.01f);
        if (g_detail_f < target) g_detail_f = target;
    }
}

void track_set_signals(int start_mode, int start_lit, int pit_closed) {
    g_sig_mode = start_mode;
    g_sig_lit = start_lit;
    g_sig_closed = pit_closed;
}

/* sequence[state] is the texture frame: 0 off, 1 lit. Start gantries end on green; the pit exit uses 2 for red. */
void apply_signals(void) {
    int i;
    for (i = 0; i < g_sig_lot_n; i++) {
        Batch *b = &g_batches[g_sig_lot[i]];
        int state, frame;
        if (b->sig_kind == 1) {
            if (g_sig_mode == 2) state = b->sig_n - 1;
            else if (g_sig_mode == 1) {
                state = g_sig_lit;
                if (b->sig_n >= 2 && state >= b->sig_n - 1) state = b->sig_n - 2;
            } else {
                state = 0;
            }
        } else {
            state = g_sig_closed ? 2 : 0;
        }
        if (state < 0) state = 0;
        if (state >= b->sig_n) state = b->sig_n - 1;
        frame = b->sig[state];
        if (frame < 0) frame = 0;
        if (frame > 1) frame = 1;
        if (b->sig_tex[frame]) b->tex = b->sig_tex[frame];
    }
}
float g_rear_near = 0.05f, g_rear_far = 150.0f;   /* the SCN's rearview ClipPlanes */
/* The far plane of the SCN's view named MAINVIEW (its ClipPlanes), 0 without one: the far plane the game gives every
   vehicle camera (spec_reglages 4.1; track_main_view_far). */
float g_main_view_far;
float g_fog_in = 600.0f, g_fog_out = 2000.0f, g_fog_density = 0.0f;
/* ~Rain Visibility: the rain's extinction (1/m) while its visibility sets the far plane (fog_weather), else 0 */
float g_fog_rain_ext = 0.0f;
/* The port's sky (~Sky Scene Light): the fog's distances times this under the rain (1: the game's). */
float g_fog_scale = 1.0f;
float g_fog_color[4] = {0.8f, 0.84f, 0.92f, 1.0f};
int g_fog;
int g_scene_loaded;
static char g_status[768];

static void tod_step(void) {
    if (!g_scene_loaded) return;
    tod_compute(weather_day_hours(), track_day_of_year(), &g_tod_step);
    g_bright = g_tod_step.bright;
    g_tod_due = 1;
}

void track_publish(void) {
    double dt = g_anim_t - g_anim_draw;
    g_anim_draw = g_anim_t;
    g_sky_t_pub = g_sky_t;
    dyn_laws(dt);
    /* The port's dynamic sky (sky.h): its clouds' wind and smoothing, the lightning's envelope, on the frame's game time. */
    sky_tick((float)dt, 0.0);
    /* The animations' clocks once a frame on the frame's game time, before its draws (from the scene's frame), and the
       steward's lamps (spec_circuits 11). */
    texanim_tick((float)dt);
    motion_tick((float)dt);
    lamps_apply();
    if (g_tod_due) {
        g_tod_due = 0;
        tod_update();
    }
}

/* The SCN's file window (spec_shared.md 2): the game folder, its SearchPath folders, its MASFiles. */
MasSearch g_files;

/* Load time (port measure, the end of the circuit: line): files read and inflated, textures given to the GPU. */
uint64_t g_ld_read_us, g_ld_tex_us;


int floats_after(const char *line, const char *key, float *out, int n) {
    const char *p = strstr(line, key);
    int i;
    if (!p) {
        return 0;
    }
    p = strchr(p, '(');
    if (!p) {
        return 0;
    }
    p++;
    for (i = 0; i < n; i++) {
        char *end;
        out[i] = strtof(p, &end);
        if (end == p) {
            return i;
        }
        p = end;
        while (*p == ' ' || *p == ',' || *p == '\t') {
            p++;
        }
    }
    return n;
}

int starts_key(const char *line, const char *key) {
    return strncasecmp(skip_blanks(line), key, strlen(key)) == 0;
}

int ints_after(const char *line, const char *key, int *out, int n) {
    const char *p = strstr(line, key);
    int i;
    if (!p) return 0;
    p = strchr(p, '(');
    if (!p) return 0;
    p++;
    for (i = 0; i < n; i++) {
        char *end;
        out[i] = (int)strtol(p, &end, 10);
        if (end == p) return i;
        p = end;
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
    }
    return n;
}

/* The line at cursor into line (cut to cap) without its "//" comment, and where the next line starts. */
const char *next_line_uncommented(const char *cursor, char *line, size_t cap) {
    size_t n = 0;
    while (cursor[n] && cursor[n] != '\n' && n + 1 < cap) {
        line[n] = cursor[n];
        n++;
    }
    line[n] = 0;
    while (cursor[n] && cursor[n] != '\n') {
        n++;
    }
    if (cursor[n] == '\n') {
        n++;
    }
    {
        char *comment = strstr(line, "//");
        if (comment) {
            *comment = 0;
        }
    }
    return cursor + n;
}

/* The places of an AIW before it is read: none; those of [AUX], which are kept by their index, at the world's origin. */
static void aiw_places_clear(void) {
    g_grid_count = g_grid_size = 0;
    g_grid_at = -1;
    memset(g_grid_on, 0, sizeof(g_grid_on));
    memset(g_alt, 0, sizeof(g_alt));
    g_alt_at = -1;
    g_alt_next = 0;
    g_teleport_count = g_pit_count = 0;
    memset(g_aux, 0, sizeof(g_aux));
    g_aux_given = 0;
    g_aux_at = -1;
}

void track_unload(void) {
    /* The track's hold on the registry of materials goes (the cars' stay with their models). */
    matreg_release(&g_matreg);
    int i;
    /* ~Wet Mirror View's target */
    glview_target_free(&g_wv.t);
    g_wv.on = 0;
    g_exit_have = 0;
    memset(g_actor, 0, sizeof(g_actor));
    crew_unload();
    /* spec_circuits 11: the animated maps, the steward's lamps, the number pylon. */
    banim_free_all();
    g_lamp_n = 0;
    g_lamp_want[0] = g_lamp_want[1] = 0;
    g_score_shown = 0;
    pylon_unload();
    shadows_scene_end();
    scene_cache_free();
    for (i = 0; i < g_cdraw_n; i++) {
        gfx_buf_free(&g_cdraw[i].vbo);
        gfx_buf_free(&g_cdraw[i].ibo);
    }
    free(g_cdraw);
    free(g_tcast);
    g_cdraw = 0;
    g_tcast = 0;
    g_cdraw_n = g_cdraw_cap = g_tcast_n = g_tcast_cap = 0;
    for (i = 0; i < g_blot_n; i++) {
        if (g_blot_tex[i]) glview_free_tex(g_blot_tex[i]);
    }
    g_blot_n = 0;
    for (i = 0; i < g_batch_count; i++) {
        gfx_buf_free(&g_batches[i].vbo);
        gfx_buf_free(&g_batches[i].ibo);
        lot_free_sized(g_batches[i].data, 0);
        lot_free_sized(g_batches[i].idx, 0);
    }
    lot_arenas_free(0);
    for (i = 0; i < g_chunk_count; i++) {
        gfx_buf_free(&g_chunk_vbo[i]);
        gfx_buf_free(&g_chunk_ibo[i]);
    }
    free(g_chunk_vbo);
    free(g_chunk_ibo);
    free(g_lot_idx);
    free(g_vis);
    free(g_piece);
    draw_cells_free();
    merged_lots_free();
    drive_regions_free();
    view_regions_free();
    load_regions_free();
    free(g_recv_mesh);
    free(g_recv_range);
    g_recv_mesh = 0;
    g_recv_range = 0;
    g_recv_mesh_n = g_recv_mesh_cap = g_recv_range_n = g_recv_range_cap = 0;
    beam_lists_free();
    movie_textures_close();
    g_chunk_vbo = g_chunk_ibo = 0;
    g_lot_idx = 0;
    g_vis = 0;
    g_piece = 0;
    g_piece_count = g_piece_cap = 0;
    g_chunk_count = 0;
    free(g_mats);
    g_mats = 0;
    g_mat_count = 0;
    free(g_mat_wet);
    g_mat_wet = 0;
    free(g_mat_frame[0]);
    free(g_mat_frame[1]);
    g_mat_frame[0] = g_mat_frame[1] = 0;
    for (i = 0; i < g_tex_count; i++) {
        /* A map a car still holds (spec_materiaux_textures 2) is freed when the car lets it go (track_return_tex). */
        if ((g_tex[i] & 0xFF000000u) != TEX_HOLD && !borrowed(g_tex[i]) && !rmap_tex(g_tex[i])) glview_free_tex(g_tex[i]);
    }
    free(g_tex_req);
    g_tex_req = 0;
    g_tex_defer = 0;
    g_tex_auto = 0;
    mas_search_free(&g_files);
    free(g_batches);
    free(g_batch_slots);
    free(g_order);
    free(g_tex_name);
    free(g_tex);
    grid_free(&g_ground);
    grid_free(&g_walls);
    grid_free(&g_trig);
    sg_free();
    hat_free(&g_hat);
    water_free();
    water_gpu_free();
    free(g_hat_in);
    g_hat_in = 0;
    g_hat_in_n = g_hat_in_cap = 0;
    g_trig_gen++;
    g_batches = 0;
    g_batch_slots = 0;
    g_order = 0;
    memset(g_order_start, 0, sizeof(g_order_start));
    g_tex_name = 0;
    g_tex = 0;
    g_batch_count = g_tex_count = 0;
    g_batch_cap = g_slot_cap = g_tex_cap = g_mat_cap = 0;
    aiw_places_clear();
    wp_clear();
    ai_values_reset();
    g_reverse_pits = 0;
    g_race_laps = 0;
    g_race_minutes = 0;
    for (i = 0; i < g_dyn_count; i++) free(g_dyn[i].poses);
    free(g_dyn);
    free(g_dyn_batch);
    memset(g_girl, 0, sizeof(g_girl));
    for (i = 0; i < 2; i++) {
        if (g_sign_tex[i]) glview_free_tex(g_sign_tex[i]);
        g_sign_tex[i] = 0;
    }
    free(g_inst_vis);
    free(g_reqs);
    free(g_sinst);
    scg_free();
    rmap_clear();
    oset_free();
    omni_clear();
    shaders_omni(0);
    g_night_mat = -1;
    g_dyn = 0;
    g_dyn_batch = 0;
    g_inst_vis = 0;
    g_reqs = 0;
    g_sinst = 0;
    scn_water_free();
    g_dyn_count = g_dyn_cap = g_inst_count = g_inst_cap = g_inst_moveable = g_req_cap = g_sinst_n = g_sinst_cap = 0;
    g_sounder_count = 0;
    g_session_mask = g_day_mask = ~0u;
    g_tod_session = -1;
    memset(g_box_inst, 0, sizeof(g_box_inst));
    memset(g_box_mat, 0, sizeof(g_box_mat));
    objects_clear();
    particles_reset();
    motion_reset();
    trackfx_reset();
    sky_reset();
    /* the sun's kept maps hold this track's casters */
    sun_keep_forget();
    g_scene_loaded = 0;
}

/* Where a track's load spends its time (microseconds), for the load's status line (log_scene). */
typedef struct LoadClocks {
    uint64_t t_start;        /* the load's start */
    uint64_t t_scn;          /* the SCN and the TDF with the MAS directories */
    uint64_t t_gmt;          /* the GMT files parsed */
    uint64_t t_lots;         /* the scene's geometry given to the GPU */
    uint64_t t_grids;        /* the grids built */
    uint64_t t_aiw;          /* the AIW and the objects */
    uint64_t t_screen;       /* the loading screen's frames */
    uint64_t prog0;          /* the programs' compile time at the start */
    uint64_t io0, zlib0;     /* the archives' read and inflate time at the start */
    unsigned opens0;         /* the files opened at the start */
} LoadClocks;

/* The scene's values before its file is read: the views, the light, no fog. */
static void scene_defaults(void) {
    g_scene.fov_y = 62.5f;
    g_scene.near_plane = 0.5f;
    g_scene.far_plane = 800.0f;
    g_rear_near = 0.05f;
    g_rear_far = 150.0f;
    g_main_view_far = 0.0f;
    g_scene.ambient[0] = g_scene.ambient[1] = g_scene.ambient[2] = 0.4f;
    g_scene.light_dir[0] = 0.28f;
    g_scene.light_dir[1] = -0.93f;
    g_scene.light_dir[2] = -0.23f;
    g_scene.light_color[0] = g_scene.light_color[1] = g_scene.light_color[2] = 1.0f;
    g_fog = 0;
    g_fog_density = 0;
    g_sky_fog_distance = 0.0f;
    detail_distance_read();
}

/* The scene's tables (batches, materials, textures, instances); 0 when memory is short. */
static int scene_tables_alloc(void) {
    int i;
    g_batch_cap = 6144;
    g_slot_cap = 16384;
    g_mat_cap = 2048;
    g_tex_cap = 1024;
    g_batches = calloc((size_t)g_batch_cap, sizeof(Batch));
    g_mats = calloc((size_t)g_mat_cap, sizeof(TMat));
    g_mat_wet = calloc((size_t)g_mat_cap, sizeof(TMatWet));
    g_mat_frame[0] = calloc((size_t)g_mat_cap, sizeof(unsigned));
    g_mat_frame[1] = calloc((size_t)g_mat_cap, sizeof(unsigned));
    g_batch_slots = malloc((size_t)g_slot_cap * sizeof(int));
    g_tex_name = calloc((size_t)g_tex_cap, sizeof(*g_tex_name));
    g_tex = calloc((size_t)g_tex_cap, sizeof(unsigned));
    g_tex_req = calloc((size_t)g_tex_cap, sizeof(TexReq));
    g_tex_defer = g_tex_req != 0;
    g_tex_auto = 0;
    g_track_tex_skip = settings_texture_skip();
    g_dyn_cap = 64;
    g_dyn = calloc((size_t)g_dyn_cap, sizeof(Dyn));
    g_inst_cap = 4096;
    g_inst_vis = calloc((size_t)g_inst_cap, sizeof(unsigned));
    if (!g_batches || !g_mats || !g_batch_slots || !g_tex_name || !g_tex || !g_dyn || !g_inst_vis) return 0;
    for (i = 0; i < g_slot_cap; i++) {
        g_batch_slots[i] = -1;
    }
    return 1;
}

/* Which track this is, by content: its two files in the log. */
static void log_scene_files(const char *gdb_path, const char *scn, const uint8_t *text, size_t size) {
    /* Which track this is, by content (docs/MULTIPLAYER.md, "Same name, other content"): the GDB and the SCN read,
       the archive each came from (none: a loose file) and their SHA-256, said once per load. Two tracks of one name
       differ here even when their names agree. */
    char line[PATH_CAP * 2 + 256], arc_gdb[96], arc_scn[96], hex[2][17];
    uint8_t sha[2][32], *gdb = 0;
    size_t gsize = 0;
    int k;
    memset(sha, 0, sizeof(sha));
    if (read_file(gdb_path, &gdb, &gsize)) net_sha256(gdb, gsize, sha[0]);
    free(gdb);
    net_sha256(text, size, sha[1]);
    for (k = 0; k < 2; k++) {
        int b;
        for (b = 0; b < 8; b++) snprintf(hex[k] + 2 * b, 3, "%02x", sha[k][b]);
    }
    if (!modfs_archive_of(gdb_path, arc_gdb, sizeof(arc_gdb)) || !arc_gdb[0]) str_copy(arc_gdb, sizeof(arc_gdb), "a loose file");
    if (!modfs_archive_of(scn, arc_scn, sizeof(arc_scn)) || !arc_scn[0]) str_copy(arc_scn, sizeof(arc_scn), "a loose file");
    snprintf(line, sizeof(line), "track: %s (%u bytes, SHA-256 %s..., from %s), SCN %s (%u bytes, SHA-256 %s..., from %s)", gdb_path,
             (unsigned)gsize, hex[0], arc_gdb, scn, (unsigned)size, hex[1], arc_scn);
    glview_log(line);
}

/* The instances' groups of the scene's mesh requests, and the moving lights' lists. */
static void prepare_groups(MeshReq *reqs, int count) {
    int i;
    /* The scene's lights (spec_eclairage): with an omni light the materials take a program with them; the meshes of
       each instance are counted (an instance of several meshes takes the list of its last one in view). */
    char line[300];
    int max_inst = -1;
    shaders_omni(omni_count() > 0);
    /* The lights are all read (the groups took theirs): the index that finds those near a mesh (omni.h). */
    omni_index();
    for (i = 0; i < count; i++) {
        if (reqs[i].inst > max_inst) max_inst = reqs[i].inst;
    }
    g_group_n = max_inst + 1;
    if (g_group_n > 0) {
        int *n_of = calloc((size_t)g_group_n, sizeof(int));
        g_group_first = malloc((size_t)g_group_n * sizeof(int));
        g_group_pick = malloc((size_t)g_group_n * sizeof(int));
        g_group_view = calloc((size_t)g_group_n, sizeof(unsigned));
        if (!n_of || !g_group_first || !g_group_pick || !g_group_view) {
            free(n_of);
            free(g_group_first);
            free(g_group_pick);
            free(g_group_view);
            g_group_first = g_group_pick = 0;
            g_group_view = 0;
            g_group_n = 0;
        } else {
            for (i = 0; i < count; i++) {
                if (reqs[i].inst >= 0) n_of[reqs[i].inst]++;
            }
            for (i = 0; i < count; i++) reqs[i].inst_meshes = reqs[i].inst >= 0 ? n_of[reqs[i].inst] : 0;
            for (i = 0; i < g_group_n; i++) g_group_first[i] = g_group_pick[i] = -1;
            free(n_of);
        }
    }
    if (g_dyn) g_dyn_list = calloc((size_t)g_dyn_cap, sizeof(OmniList));
    omni_status(line, sizeof(line));
    glview_log(line);
}

/* The lots' reserve for the scene's GMT files, from their sizes. */
static void reserve_lots(const MeshReq *reqs, int count) {
    int i;
    /* The lots' block (see lot_realloc), from the bytes of the scene's GMT files. */
    size_t gmt_sum = 0, want;
    char line[160];
    for (i = 0; i < count; i++) {
        uint8_t head[4];
        size_t got = 0, full = 0;
        if (mas_search_peek(&g_files, reqs[i].file, head, 0, &got, &full)) gmt_sum += full;
    }
    want = gmt_sum / LOT_SHARE_DEN * LOT_SHARE_NUM;
    want = (want + (2u << 20)) & ~(size_t)((1u << 20) - 1u);
    if (want > (72u << 20)) want = 72u << 20;
    /* No block of their own any more: the lots are large blocks of the heap (main.c's large-block space).
       "lotarena" in vita3k.txt (tests) takes the block as before. */
    if (glview_compat_word("lotarena") && !lot_arena_add(want)) lot_arena_add(LOT_MORE);
    snprintf(line, sizeof(line), "track lots: %d GMT files of %u KiB in all, %u KiB reserved for the lots in %d blocks", count,
             (unsigned)(gmt_sum / 1024u), g_arena_n ? (unsigned)(want / 1024u) : 0u, g_arena_n);
    glview_log(line);
}

/* A game mesh: the fixed ground, collision and triggers, and the free objects (see g_cc). Its file and its triangles
   are asked before anything drawn. */
int req_is_game(const MeshReq *q) {
    return q->obj_type >= 0 || (!q->moveable && ((q->flags & (MESH_HAT | MESH_COLL)) || q->trigger));
}

/* A request's file read and its mesh made: a copy of the parse of a file several lines name (~Shared Mesh Files), else
   the file pulled and parsed (a GMT, or a HeightFile's grid). *pulled: the file was found. 1 when there is a mesh. */
static int mesh_of_request(const MeshReq *q, GmtMesh *mesh, int refused, int *pulled, uint64_t *t_gmt) {
    uint8_t *data = 0;
    size_t bytes = 0;
    uint64_t t0;
    int parsed;
    *pulled = 0;
    if (refused) return 0;
    if (shared_mesh_take(q, mesh)) {
        *pulled = 1;
        return 1;
    }
    if (!pull(q->file, &data, &bytes)) return 0;
    *pulled = 1;
    mem_need(0);
    t0 = prof_now();
    /* Port load peak: an encrypted file is decrypted in its own buffer, and the file goes as soon as it is parsed,
       before its meshes join the lots (the same meshes: gmt.c). */
    parsed = req_mesh_parse(q, data, bytes, mesh, 1);
    *t_gmt += prof_now() - t0;
    free(data);
    if (parsed) shared_mesh_keep(q, mesh);
    return parsed;
}

/* One mesh of the scene: its file read and parsed, its triangles counted for the collision check, the mesh adopted
   into the scene; 1 when it was. */
static int load_mesh(MeshReq *reqs, int i, GmtMesh *mesh, int coll_refuse, uint64_t *t_gmt) {
    int adopted = 0;
    const MeshReq *q = &reqs[i];
    int game = req_is_game(q);
    int ok, parsed;
    if (game) {
        g_cc.meshes++;
        mem_need(1);
        gmt_need_geometry(1);
    }
    parsed = mesh_of_request(q, mesh, game && g_cc.meshes == coll_refuse, &ok, t_gmt);
    mem_need(0);
    shared_mesh_done(q);
    if (ok) {
        unsigned got0 = g_cc.got;
        g_cc.limit = 0;
        if (g_survey.on) {
            /* A GMT of no primitive (its count at 0x174): nothing to draw or to test, for the game too. */
            uint8_t head[0x178];
            size_t got = 0, full = 0;
            int empty = !parsed && mas_search_peek(&g_files, reqs[i].file, head, sizeof(head), &got, &full) && got >= sizeof(head) &&
                        (head[0x174] | head[0x175] | head[0x176] | head[0x177]) == 0;
            sv_req_result(i, parsed ? SVS_LOADED : empty ? SVS_EMPTY : SVS_UNREAD, parsed ? mesh : 0);
        }
        if (parsed) {
            /* The scene's one registry of materials by name (spec_materiaux_textures 1): a name read before keeps
               its first definition. */
            if (matreg_mesh(mesh, &g_matreg)) g_track_matreg_taken++;
            {
                /* The track, loaded first, can make the scene's texture MIRROR: primitive by primitive, each one's
                   material (spec_retros_cockpit 1.8). */
                CockpitIo io = {0, mirror_read, 0};
                int pi;
                for (pi = 0; pi < mesh->prim_count; pi++) {
                    int mt = mesh->prims[pi].material;
                    if (mt >= 0 && mt < mesh->material_count) cockpit_mirror_note(&mesh->materials[mt], &io);
                }
            }
            g_cur_trigger = reqs[i].trigger;
            g_cur_pit = reqs[i].pit;
            adopt(mesh, &reqs[i], i);
            g_cur_trigger = g_cur_pit = 0;
            adopted = 1;
        }
        if (game) {
            g_cc.want += (unsigned)mesh->file_tris;
            g_cc.nodraw += mesh->nodraw;
            if (g_cc.got - got0 != (unsigned)mesh->file_tris) {
                /* Short for want of memory (the load fails), or because a table of the port is full (said, and the
                   load goes on as it always did). */
                if (!mesh->lost && (mesh->over || g_cc.limit)) {
                    g_cc.over_meshes++;
                    cc_name(reqs[i].file, "beyond a table of the port");
                } else {
                    g_cc.short_meshes++;
                    cc_name(reqs[i].file, "triangles left out");
                }
            }
        }
        gmt_free(mesh);
    } else if (g_survey.on && !game) {
        uint8_t head[4];
        size_t got = 0, full = 0;
        sv_req_result(i, mas_search_peek(&g_files, reqs[i].file, head, 0, &got, &full) ? SVS_UNREAD : SVS_ABSENT, 0);
    }
    if (!ok && game) {
        /* Not in the scene's folders and archives (the game has no such mesh either), or there and not read. */
        uint8_t head[4];
        size_t got = 0, full = 0;
        if (mas_search_peek(&g_files, reqs[i].file, head, 0, &got, &full)) {
            g_cc.unread++;
            cc_name(reqs[i].file, "file not read");
            if (g_survey.on) sv_req_result(i, SVS_UNREAD, 0);
        } else {
            g_cc.absent++;
            if (g_survey.on) sv_req_result(i, SVS_ABSENT, 0);
        }
    }
    return adopted;
}

/* The scene's geometry given to the GPU (its static buffers' bytes then kept in the scene cache, track_cache.c), then
   the particles' maps and the scene's textures. */
static void upload_scene(uint64_t *t_lots, uint64_t *t_grids) {
    int was = glview_mem_category(GLM_TRACK_GEO);
    upload_batches();
    scene_cache_end();
    glview_budget_done(GLM_TRACK_GEO);
    *t_grids = prof_now();
    *t_lots = *t_grids - *t_lots;
    /* The effects (spec_effets 19.5): their maps (sized from their files) and their vertices at Special FX 4 are held
       back before the scene's maps take what is left; their maps load after the scene's plan (until then the
       scene's maps are only noted, TEX_HOLD), with Texture Detail's skip unless NoReduceDetail. */
    tdf_window(1);
    particles_plan(track_texture_kib);
    tdf_window(0);
    flush_textures();
    glview_mem_category(GLM_EFFECTS);
    tdf_window(1);
    particles_load_textures(track_texture);
    tdf_window(0);
    glview_mem_category(was);
}

/* The track's AIW, beside its GDB. */
static void read_aiw(const char *gdb_path) {
    char aiw[320];
    uint8_t *text = 0;
    size_t size = 0;
    if (sibling(gdb_path, ".aiw", aiw, sizeof(aiw))) {
        /* The AIW (grid, pits, the AI's path) is game data: asked like game geometry. */
        int ok;
        mem_need(1);
        ok = read_file(aiw, &text, &size);
        mem_need(0);
        if (ok) {
            /* Twelve installed AIW (Essington, Joesville, Mills, Sardian Heights, Toban) carry NUL bytes in their
               header comment, as most .cam files do: read as blanks (race.c reads the .cam so), the game's lines go on
               past them. */
            size_t k;
            for (k = 0; k < size; k++) {
                if (!text[k]) text[k] = ' ';
            }
            parse_aiw((char *)text);
            free(text);
        } else {
            g_cc.aiw_unread = 1;
            cc_name("AIW", "file not read");
        }
    }
}

/* The wet fog's levels the scene did not give. */
static void wet_fog_levels(void) {
    float L = g_wfog.have_level ? g_wfog.level : 0.125f;
    g_wfog.level = L < 0.01f ? 0.01f : L > 0.99f ? 0.99f : L;
    if (!g_wfog.have_inter) {
        g_wfog.inter[0] = 175.0f;
        g_wfog.inter[1] = 675.0f;
    }
    if (!g_wfog.have_rainy) {
        g_wfog.rainy[0] = 0;
        g_wfog.rainy[1] = 150.0f;
    }
    g_wfog.inter[2] = g_wfog.have_dens ? g_wfog.dens[0] : g_wfog.dry[2] + (0.01f - g_wfog.dry[2]) * g_wfog.level;
    g_wfog.rainy[2] = g_wfog.have_dens ? g_wfog.dens[1] : 0.01f;
}

/* The effects' groove and wet band, and the AI's grips of the main road. */
static void track_surface_ready(void) {
    /* The effects' reserves, the groove and the wet band (spec_effets 2, 11; spec_meteo 4). */
    {
        ParticlesTrack pt;
        pt.groove_width = g_wfog.groove_dry;
        pt.groove_height = g_wfog.groove_h;
        pt.groove_wet_width = g_wfog.groove_wet;
        particles_track_ready(&pt);
    }
    {
        /* AIDryGrip / AIWetGrip without the GDB key: Dry and Wet of the material under grid slot 0, by a vertical ray
           (spec_circuits 2.4). */
        float gy, n[3];
        const TrackTerrain *t = 0;
        if (g_grid_count > 0 && track_surface(g_grid[0][0], g_grid[0][2], g_grid[0][1] + 2.0f, &gy, n, &t) && t) {
            char v[32];
            snprintf(v, sizeof(v), "%g", t->dry);
            gdb_put("AIDryGrip", v);
            snprintf(v, sizeof(v), "%g", t->wet);
            gdb_put("AIWetGrip", v);
        }
    }
}

/* The scene's line in the log and the load's status: what was loaded, the scene's keys, where the time went. */
static void log_scene(const LoadClocks *clk, int loaded, int count) {
    int i;
    uint64_t io1, zlib1;
    unsigned opens1;
    /* The collision triangles of the player's pass: the walls plus the CollTarget ground; the share of that ground
       whose face (as track_feelers winds it) looks up. The moveable instances and the free objects; the instances
       each session hides (practice, qualifying, warm-up, race). */
    static const int k_ses[4] = {1, 5, 6, 7};
    int road = 0, up = 0, rot = 0, hidden[4] = {0, 0, 0, 0}, s, n = g_inst_count < g_inst_cap ? g_inst_count : g_inst_cap;
    for (i = 0; i < g_ground.count; i++) {
        const float *t = g_ground.tri + (size_t)i * 9;
        if (!g_ground.coll[i]) continue;
        road++;
        if ((t[8] - t[2]) * (t[3] - t[0]) - (t[6] - t[0]) * (t[5] - t[2]) > 0) up++;
    }
    int near_id = -1;
    float near_d = 1.0e30f, near_p[3] = {0, 0, 0};
    for (i = 0; i < g_dyn_count; i++) rot += g_dyn[i].kind == DYN_ROTATE && g_dyn[i].count > 0;
    for (s = 0; s < 4; s++) {
        unsigned m = session_mask(k_ses[s]);
        for (i = 0; i < n; i++) hidden[s] += (g_inst_vis[i] & ~m) != 0;
    }
    /* The free object nearest grid slot 0 (where to look for one in a test). */
    for (i = 0; i < objects_count() && g_grid_count > 0; i++) {
        float p[3], r[9], d;
        if (!objects_pose(i, p, r)) continue;
        d = (p[0] - g_grid[0][0]) * (p[0] - g_grid[0][0]) + (p[2] - g_grid[0][2]) * (p[2] - g_grid[0][2]);
        if (d < near_d) {
            near_d = d;
            near_id = i;
            memcpy(near_p, p, sizeof(near_p));
        }
    }
    {
        /* The scene's keys of spec_scene_reflets (g3), said once per load. */
        char line[640];
        int bb = 0, rb = 0, k;
        for (k = 0; k < g_dyn_count; k++) {
            bb += (g_dyn[k].kind == DYN_BILLBOARD || g_dyn[k].kind == DYN_STAMP) && g_dyn[k].count > 0;
            rb += g_dyn[k].rot && g_dyn[k].obj >= 0;
        }
        snprintf(line, sizeof(line),
                 "scene keys: %d MeshFile lines, Billboard %d, Stamp %d (%d drawn turned to the view), ROTATE %d (%d free objects), "
                 "Pos/Orient poses %d, Reflect meshes %d, ReflectPlane %s (%.3f %.3f %.3f %.3f), GroupMethod %s, Group %d, "
                 "ReflectionMapper %d, IncludeFile %d, Planes<=4 %d, ZBias %d, ZBuffer=False %d, Clear %d/%d (%.0f %.0f %.0f / %.0f %.0f %.0f), "
                 "Render=False on an instance line %d (not drawn), DepthPush %d",
                 count, g_scn.billboards, g_scn.stamps, bb, g_scn.rotates, rb, g_scn.own_poses, g_scn.reflect_meshes,
                 g_scn.plane_on ? "on" : "off", g_scn.plane[0], g_scn.plane[1], g_scn.plane[2], g_scn.plane[3],
                 g_scn.group_method == 0x2000 ? "Dynamic" : g_scn.group_method == 0x1000 ? "LinkSingle" : "none", g_scn.groups,
                 g_scn.mappers, g_scn.includes, g_scn.planes_small, g_scn.zbias, g_scn.zbuffer_off, g_scn.clear[0], g_scn.clear[1],
                 g_scn.color[0][0] * 255.0f, g_scn.color[0][1] * 255.0f, g_scn.color[0][2] * 255.0f, g_scn.color[1][0] * 255.0f,
                 g_scn.color[1][1] * 255.0f, g_scn.color[1][2] * 255.0f, g_scn.unrendered, g_scn.depth_push);
        glview_log(line);
    }
    snprintf(g_status, sizeof(g_status), "track: %d/%d meshes, %d batches, %d materials, %d tex, vertices %u KiB, %s, ground %d, walls %d, %d terrains, grid %d, pits %d, "
             "collision %d (ground %d, %d %% facing up), instances %d of which %d movable, objects %d (cones %d, posts %d, signs %d), "
             "rotations %d, hidden practice/qualifying/warm-up/race %d/%d/%d/%d, object %d at %.0f m from the grid (%.1f %.2f %.1f)",
             loaded, count, g_batch_count, g_mat_count, g_tex_count, (unsigned)(g_vertex_bytes / 1024u), shaders_status(), g_hat.count, g_walls.count, g_ter_count, g_grid_count, g_pit_count,
             g_walls.count + road, road, road ? (int)(100.0f * (float)up / (float)road + 0.5f) : 0, g_inst_count, g_inst_moveable,
             objects_count(), objects_of_type(OBJ_CONE), objects_of_type(OBJ_POST), objects_of_type(OBJ_SIGN), rot, hidden[0],
             hidden[1], hidden[2], hidden[3], near_id, near_id >= 0 ? sqrtf(near_d) : 0.0f, near_p[0], near_p[1], near_p[2]);
    {
        /* Where the load's time went (ms), kept short (race.c's status holds this line): loading screen frames, SCN
           and TDF with the MAS directories, files read (of which archive reads, inflating, files opened), GMT
           parsing, textures given to the GPU, programs made (compiles or cache), then batches, grids and AIW. */
        size_t n = strlen(g_status);
        mas_stats(&io1, &zlib1, &opens1);
        snprintf(g_status + n, sizeof(g_status) - n,
                 ", loading %u ms (screen/scn/read/gmt/tex/prog/end %u/%u/%u/%u/%u/%u/%u; read: io %u zlib %u, %u opened)",
                 (unsigned)((prof_now() - clk->t_start) / 1000u), (unsigned)(clk->t_screen / 1000u), (unsigned)(clk->t_scn / 1000u),
                 (unsigned)(g_ld_read_us / 1000u), (unsigned)(clk->t_gmt / 1000u), (unsigned)(g_ld_tex_us / 1000u),
                 (unsigned)((shaders_compile_us() - clk->prog0) / 1000u), (unsigned)((clk->t_lots + clk->t_grids + clk->t_aiw) / 1000u),
                 (unsigned)((io1 - clk->io0) / 1000u), (unsigned)((zlib1 - clk->zlib0) / 1000u), opens1 - clk->opens0);
        n = strlen(g_status);
        snprintf(g_status + n, sizeof(g_status) - n, ", %d GMT drawn with the definition of a material read before", g_track_matreg_taken);
        {
            char line[200];
            matreg_line(line, sizeof(line));
            glview_log(line);
        }
        /* ~Wet Track Look: the track's roads and what draws them (the "wet:" lines, race.c) */
        if (port_on(PORT_WET_TRACK_LOOK)) {
            char line[1400];
            track_wet_survey(line, sizeof(line));
            if (line[0]) glview_log(line);
        }
    }
}

/* The collision check (see g_cc), said once per load; 0 when it is short. */
static int collision_check(void) {
    /* The collision check (see g_cc): one line per load, the triangles of the game meshes' files against those
       given to the grids and the objects. A short count is not a session to start: the track is unloaded and the
       load fails with its message (main.c shows track_status and writes it to the log). */
    char line[800];
    int bad = g_cc.unread || g_cc.short_meshes || g_cc.tri_refused || g_cc.grids_failed || g_cc.objects_lost || g_cc.aiw_unread;
    int tables = g_cc.over_meshes || g_cc.scn_over;
    snprintf(line, sizeof(line),
             "collision check: %s: %d game meshes (ground, collision, triggers, free objects), %u triangles in their files, %u kept "
             "(grids: ground %d, walls %d, triggers %d; %d free objects); files not found %d, not read %d; meshes short of triangles "
             "for want of memory %d; triangles a grid refused %d; grids without cells %d, without boxes %d; objects not made %d; "
             "AIW %s; beyond the port's tables: %d meshes, %d MeshFile lines; given up for the collision: %u lots of drawn vertices "
             "(%u KiB), %d primitives kept without their drawing%s%s",
             bad ? "INCOMPLETE, THE TRACK IS NOT STARTED" : tables ? "complete but for the port's tables" : "complete", g_cc.meshes,
             g_cc.want, g_cc.got, g_ground.count, g_walls.count, g_trig.count, objects_count(), g_cc.absent, g_cc.unread,
             g_cc.short_meshes, g_cc.tri_refused, g_cc.grids_failed, g_cc.grids_slow, g_cc.objects_lost,
             g_cc.aiw_unread ? "not read" : "read", g_cc.over_meshes, g_cc.scn_over, g_cc.lots_given, g_cc.lots_given_kib, g_cc.nodraw,
             g_cc.names[0] ? "; " : "", g_cc.names);
    glview_log(line);
    return !bad;
}
/* The scene's meshes, one by one, with the loading screen's progress; the count adopted. */
static int load_scene_meshes(MeshReq *reqs, int count, GmtMesh *mesh, TrackProgress progress, LoadClocks *clk) {
    int i, coll_refuse, loaded = 0;
    /* Test word "collrefuse=N" (vita3k.txt): the file of the Nth game mesh is taken as not read, to see the load
       refuse a track whose collision is short. */
    coll_refuse = glview_compat_value("collrefuse", 0);
    shared_meshes_begin(reqs, count);
    for (i = 0; i < count; i++) {
        loaded += load_mesh(reqs, i, mesh, coll_refuse, &clk->t_gmt);
        gmt_need_geometry(0);
        /* The game's loading screen: the meshes it has loaded once this one is; a picture when more than a second has
           passed since the last (loadbar.h). */
        if (progress) {
            uint64_t t0 = prof_now();
            loadbar_scene_meshes(reqs[i].game_loads);
            clk->t_screen += prof_now() - t0;
        }
    }
    if (progress) {
        /* The MeshFile lines after the last mesh the port loads. */
        uint64_t t0 = prof_now();
        loadbar_scene_meshes(g_scn_loads);
        clk->t_screen += prof_now() - t0;
    }
    shared_meshes_end();
    return loaded;
}


/* The scene's collision grids: the ground, the walls and the triggers. */
static void build_grids(void) {
    sg_finish();
    grid_build(&g_ground);
    grid_build(&g_walls);
    grid_build(&g_trig);
    g_trig_gen++;
    /* The regions loaded while driving: their builder, once the scene's ground and search grid are made; the regions
       seen while driving, theirs. */
    drive_regions_start();
    view_regions_start();
}

int track_load(const char *gdb_path, TrackProgress progress, void *ctx) {
    MeshReq *reqs;
    static GmtMesh mesh;
    char scn[320];
    char scn_dir[PATH_CAP];
    uint8_t *text = 0;
    size_t size = 0;
    int count = 0;
    int loaded;
    LoadClocks clk;
    clk.t_start = prof_now();
    clk.t_gmt = 0;
    clk.t_screen = 0;
    clk.prog0 = shaders_compile_us();
    track_unload();
    /* A scene's one registry of textures starts empty: the texture MIRROR is not made yet (spec_retros_cockpit 1.8). */
    cockpit_mirror_scene();
    memset(&g_cc, 0, sizeof(g_cc));
    g_ld_read_us = g_ld_tex_us = 0;
    mas_stats(&clk.io0, &clk.zlib0, &clk.opens0);
    scene_defaults();
    /* The scene's texts (SCN, TDF, GDB) are game data: asked like game geometry (mem_need) until the meshes begin. */
    mem_need(1);
    if (!sibling(gdb_path, ".scn", scn, sizeof(scn)) || !read_file(scn, &text, &size)) {
        mem_need(0);
        snprintf(g_status, sizeof(g_status), "SCN not found for %s", gdb_path);
        return 0;
    }
    if (!scene_tables_alloc()) {
        mem_need(0);
        free(text);
        track_unload();
        str_copy(g_status, sizeof(g_status), "not enough memory");
        return 0;
    }
    memset(&g_wfog, 0, sizeof(g_wfog));
    g_wfog.groove_wet = 4.0f;
    g_wfog.groove_dry = 4.0f;
    g_wfog.groove_h = 0;
    parent_of(scn, scn_dir, sizeof(scn_dir));
    log_scene_files(gdb_path, scn, text, size);
    clk.t_scn = prof_now();
    /* Each folder the scene's lookups walk (game folder, SearchPaths, MASFiles, TDF) is listed once while the scene's
       files are read: fsutil.c gives the same answers as without (nothing is written to them meanwhile). */
    fs_cache_begin();
    /* The scene's shadows (shadows.c): the PLR's choices are read now, as the game reads them at the scene's load. */
    shadows_scene_begin();
    g_max_shadow_range = 350.0f;
    tdf_load(gdb_path);
    if (progress) {
        /* The game's loading screen (loadbar.h): the scene's MeshFile lines counted, then its file opened (the colour, the
           picture, a first picture at once). */
        uint64_t t0 = prof_now();
        loadbar_scene_start(scn, scn_meshfile_lines((const char *)text));
        loadbar_scene_file();
        clk.t_screen += prof_now() - t0;
    }
    stream_begin(gdb_path);
    parse_scn((char *)text, scn_dir, &g_reqs, &count);
    stream_end();
    reqs = g_reqs;
    shadows_set_range(g_max_shadow_range);
    sky_resolve(reqs, count);
    sky_cloud_maps(gdb_path);
    prepare_groups(reqs, count);
    mem_need(0);
    free(text);
    text = 0;
    if (g_scn.include_fail) {
        /* An IncludeFile the scene's window has not (or one more than 16 deep): the game's load stops there. */
        fs_cache_end();
        track_unload();
        snprintf(g_status, sizeof(g_status), "IncludeFile not found in %s", scn);
        return 0;
    }
    if (g_scn.rmap_fail) {
        /* A reflection mapper's map that cannot be made: the game's scene load stops in error. */
        fs_cache_end();
        track_unload();
        snprintf(g_status, sizeof(g_status), "Error initializing scene file %s (ReflectionMapper)", scn);
        return 0;
    }
    ground_load(scn, reqs, count, &mesh);
    clk.t_scn = prof_now() - clk.t_scn - clk.t_screen;
    /* The SCN's fog is the dry state of the weather's (spec_meteo 3.4). */
    g_wfog.dry[0] = g_fog_in;
    g_wfog.dry[1] = g_fog_out;
    g_wfog.dry[2] = g_fog_density;
    reserve_lots(reqs, count);
    /* The number pylon's font and picture, read from the scene's window, and the steward's lamps by name, before the
       batches are made (spec_circuits 11). */
    pylon_load(pull);
    lamps_prepare(reqs, count);
    /* From here to the last mesh, game geometry that finds no room takes it from the lots (lots_give_up). */
    mem_set_relief(lots_give_up);
    loaded = load_scene_meshes(reqs, count, &mesh, progress, &clk);
    /* The player's pit crew and lane worker (spec_stands 8.2 to 8.4), with the scene's instances. */
    actors_load();
    /* The grid hostesses' models (spec_mods_seuls 8), when VehiclesDir has CDB.MAS and CMAPS.MAS. */
    girls_load(gdb_path);
    if (g_scg_n) {
        /* The groups' bounds from their instances' vertices (spec_scene_reflets 6); the SCN's method until a camera
           sets its own. */
        scg_bounds();
        g_scg_on = calloc((size_t)g_scg_n, 1);
        g_scg_method = g_scn.group_method;
        scg_log();
    }
    mem_set_relief(0);
    /* GPU memory budget (port): the scene's geometry first, whole; then its maps, at the level their sizes allow;
       then the effects' maps (raindrop.tga, wetline.tga... of commonmaps.mas), which belong to the essentials. All
       while the scene's files are open. */
    clk.t_lots = prof_now();
    upload_scene(&clk.t_lots, &clk.t_grids);
    fs_cache_end();
    clk.t_grids = prof_now();
    build_grids();
    clk.t_aiw = prof_now();
    clk.t_grids = clk.t_aiw - clk.t_grids;
    track_occupy_pit(-1);
    memset(g_pit_valid, 0, sizeof(g_pit_valid));
    memset(g_garage_valid, 0, sizeof(g_garage_valid));
    g_pit_count = 0;
    read_aiw(gdb_path);
    /* The free objects find their road on the AIW (spec_circuits 4.4). */
    objects_finish();
    clk.t_aiw = prof_now() - clk.t_aiw;
    /* ~Standing Water: the water map over the AIW's corridor, from the ground just built (port.h). */
    water_load(scn, reqs, count, &mesh);
    scn_water_free();
    /* The weather's fog states (spec_meteo 3.4): the AIW's, or the game's defaults (175 / 675 m, 0 / 150 m, the
       intermediate density dry + (0.01 - dry) L, the deluge's 0.01, L = 0.125 held to [0.01, 0.99]). */
    wet_fog_levels();
    view_regions_ready_load(); /* the seen regions around the first places: the first frame finds them drawn */
    track_surface_ready();
    log_scene(&clk, loaded, count);
    if (!collision_check()) {
        glview_log(g_status);
        track_unload();
        /* Short: the menus' message line holds 95 characters (apps.c); the figures are in the log line above. */
        str_copy(g_status, sizeof(g_status), "Track not loaded: no memory for its collision. Quit and restart the game.");
        return 0;
    }
    g_scene_loaded = loaded > 0;
    /* The sky's end of the load (spec_ciel 4.1): its keys, its clouds' draws, its line. */
    if (g_scene_loaded) sky_loaded();
    /* The port's animated pit crew (crew.h), where the game makes its crew (STARTBOX.GMT loaded). */
    if (g_scene_loaded) crew_load(g_actor[0] > 0);
    return g_scene_loaded;
}

const char *track_status(void) {
    return g_status;
}

int track_grid_count(void) {
    int n = g_grid_size > GAME_FIELD_MAX ? g_grid_size : GAME_FIELD_MAX;
    return g_grid_count <= 0 ? 0 : n < GRID_SLOTS ? n : GRID_SLOTS;
}

int track_grid(int index, float pos[3], float *yaw) {
    int j, k;
    if (g_grid_count <= 0) {
        pos[0] = pos[1] = pos[2] = 0;
        *yaw = 0;
        return 0;
    }
    if (index < 0 || index >= track_grid_count()) {
        index = 0;
    }
    if (!g_grid_on[index]) {
        /* A slot the file does not give: its column goes on at the spacing of its last two slots (the last given one, j,
           and j - 2), with j's heading; with fewer than two in the column, slot 0. */
        for (j = index - 2; j >= 0 && !g_grid_on[j]; j -= 2) {
        }
        if (j >= 2 && g_grid_on[j - 2]) {
            float f = (float)(index - j) * 0.5f;
            for (k = 0; k < 3; k++) pos[k] = g_grid[j][k] + (g_grid[j][k] - g_grid[j - 2][k]) * f;
            *yaw = g_grid[j][3];
            return 1;
        }
        index = 0;
    } else if (g_start_loc != 0) {
        pos[0] = g_alt[index][0];
        pos[1] = g_alt[index][1];
        pos[2] = g_alt[index][2];
        *yaw = g_alt[index][3];
        return 1;
    }
    pos[0] = g_grid[index][0];
    pos[1] = g_grid[index][1];
    pos[2] = g_grid[index][2];
    *yaw = g_grid[index][3];
    return 1;
}
