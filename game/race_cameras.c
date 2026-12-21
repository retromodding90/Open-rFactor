/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The cameras (spec_cameras): the vehicle's and the track's camera files, the tracking and trackside cameras,
   the views attached to a car, the drone, the swingman, the camera paths, the cameras' step and frame, the camera
   manager's queries and the free view. */
#include "race.h"

#include "ai.h"
#include "apps.h"
#include "cockpit.h"
#include "common.h"
#include "controls.h"
#include "crew.h"
#include "display.h"
#include "fsutil.h"
#include "gamerand.h"
#include "garage.h"
#include "glview.h"
#include "hud.h"
#include "lang.h"
#include "lights.h"
#include "loadbar.h"
#include "net.h"
#include "netreplay.h"
#include "objects.h"
#include "occl.h"
#include "particles.h"
#include "physics.h"
#include "prof.h"
#include "profile.h"
#include "rainfx.h"
#include "replay.h"
#include "scalar.h"
#include "sky.h"
#include "results.h"
#include "season.h"
#include "ffb.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shadows.h"
#include "simthread.h"
#include "plat.h"
#include "port.h"
#include "sound.h"
#include "spotter.h"
#include "spin.h"
#include "splash.h"
#include "steering.h"
#include "stepin.h"
#include "studio.h"
#include "track.h"
#include "vec3.h"
#include "vfx.h"
#include "water.h"
#include "weather.h"
#include "weather_fx.h"
#include "camera.h"
#include "cinema.h"
#include "pylon.h"
#include "drone.h"

#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

#include "race_internal.h"

static void trackside_step(float dt);

static int floats_of(const char *line, const char *key, float *out, int n) {
    const char *p = strstr(line, key);
    int got = 0;
    if (!p) return 0;
    p += strlen(key);
    while (*p == ' ' || *p == '=' || *p == '(') p++;
    while (got < n && *p) {
        char *end;
        float v = strtof(p, &end);
        if (end == p) break;
        out[got++] = v;
        p = end;
        while (*p == ' ' || *p == ',') p++;
    }
    return got;
}

static const char *line_of(const char *p, char *out, size_t cap) {
    size_t n = 0;
    while (*p && *p != '\n' && *p != '\r') {
        if (n + 1 < cap) out[n++] = *p;
        p++;
    }
    while (*p == '\n' || *p == '\r') p++;
    out[n] = 0;
    {
        char *c = strstr(out, "//");
        if (c) *c = 0;
    }
    return p;
}

/* LocalCam blocks go to the vehicle set being read, TrackingCam / StaticCam blocks to the track list (the main
   thread's: on a thread that prepares a car, physics.h phys_work_private, such a block gives its reads to the main
   thread). The thread's own. */
static PLAT_THREAD_LOCAL VehCams *g_parse_vc;

static int fixed_name(const char *name) {
    return strcasecmp(name, "COCKPIT") == 0 || strcasecmp(name, "TVCOCKPIT") == 0 || strcasecmp(name, "NOSECAM") == 0 ||
           strcasecmp(name, "SWINGMAN") == 0;
}

static void parse_cams(const char *text) {
    char line[256];
    const char *p = text;
    LocalCam *lc = 0;
    TrackCam *tc = 0;
    int depth = 0;
    while (*p) {
        const char *s;
        p = line_of(p, line, sizeof(line));
        s = str_trim(line);
        if (!*s) continue;
        if (strchr(s, '{')) {
            depth++;
            continue;
        }
        if (strchr(s, '}')) {
            if (--depth <= 0) {
                depth = 0;
                lc = 0;
                tc = 0;
            }
            continue;
        }
        if (depth == 0) {
            const char *eq = strchr(s, '=');
            char name[24];
            if (!eq) continue;
            str_copy(name, sizeof(name), str_trim((char *)eq + 1));
            lc = 0;
            tc = 0;
            if (strncasecmp(s, "LocalCam", 8) == 0 && g_parse_vc) {
                /* A fixed name read twice: the last block wins. Other names fill the onboard list. */
                int k;
                for (k = 0; k < g_parse_vc->count && fixed_name(name); k++) {
                    if (strcasecmp(g_parse_vc->cam[k].name, name) == 0) lc = &g_parse_vc->cam[k];
                }
                if (!lc && g_parse_vc->count < LOCAL_CAMS) lc = &g_parse_vc->cam[g_parse_vc->count++];
                if (lc) {
                    memset(lc, 0, sizeof(*lc));
                    str_copy(lc->name, sizeof(lc->name), name);
                    lc->fov[0] = lc->fov[1] = 62.5f;
                    lc->clip[0] = 0.3f;
                    lc->clip[1] = 700.0f;
                    lc->lod = 1.0f;
                }
            } else if ((strncasecmp(s, "TrackingCam", 11) == 0 || strncasecmp(s, "StaticCam", 9) == 0) && g_tcam_count < TRACK_CAMS) {
                if (phys_work_is_private()) {
                    phys_work_refuse();
                    continue;
                }
                tc = &g_tcam[g_tcam_count++];
                memset(tc, 0, sizeof(*tc));
                str_copy(tc->name, sizeof(tc->name), name);
                tc->tracking = strncasecmp(s, "TrackingCam", 11) == 0;
                tc->fov[0] = 60.0f;
                tc->fov[1] = 45.0f;
                tc->clip[0] = 0.5f;
                tc->clip[1] = 1500.0f;
                tc->lod = 1.0f;
                tc->groups = 1;
                tc->zoom = 1.0f;
                tc->lvol = 1.0f;
                /* Reader default 100 m for a TrackingCam, constructor default 25 m for a StaticCam. */
                tc->act_radius = tc->tracking ? 100.0f : 25.0f;
            }
            continue;
        }
        if (lc) {
            floats_of(s, "Fov", lc->fov, 2);
            floats_of(s, "ClipPlanes", lc->clip, 2);
            floats_of(s, "LODMultiplier", &lc->lod, 1);
            floats_of(s, "PositionOffset", lc->pos, 3);
            floats_of(s, "OrientationOffset", lc->ori, 3);
            floats_of(s, "OrientationRate", lc->rate, 3);
            floats_of(s, "RadiusLimits", lc->radius_limits, 2);
            if (strncasecmp(s, "PitchLimits", 11) == 0) lc->have_pitch_limits = floats_of(s, "PitchLimits", lc->pitch_limits, 2) > 0;
            if (strncasecmp(s, "Radius=", 7) == 0) floats_of(s, "Radius", &lc->radius, 1);
        } else if (tc) {
            float f = 0;
            if (strncasecmp(s, "Position=", 9) == 0) floats_of(s, "Position", tc->pos, 3);
            if (strncasecmp(s, "PositionOffset", 14) == 0) floats_of(s, "PositionOffset", tc->offset, 3);
            if (strncasecmp(s, "Orientation=", 12) == 0) floats_of(s, "Orientation", tc->ori, 3);
            floats_of(s, "Fov", tc->fov, 2);
            floats_of(s, "ClipPlanes", tc->clip, 2);
            floats_of(s, "LODMultiplier", &tc->lod, 1);
            floats_of(s, "ActivationLocation", tc->act, 3);
            floats_of(s, "ActivationRadius", &tc->act_radius, 1);
            floats_of(s, "TrackingRate", &tc->track_rate, 1);
            floats_of(s, "MovementRate", &tc->move_rate, 1);
            if (strncasecmp(s, "Flags1", 6) == 0 && floats_of(s, "Flags1", &f, 1)) tc->flags = (int)f;
            if (strncasecmp(s, "Groups", 6) == 0 && floats_of(s, "Groups", &f, 1)) tc->groups = (int)f;
            /* The game's keys are read without case. */
            if (strncasecmp(s, "ListenerPos", 11) == 0 && floats_of(s + 11, "", tc->lpos, 3) == 3) {
                /* Method 8 gives it only above -1.7014117e38 (the unset mark); a file's value always is. */
                tc->lpos_set = tc->lpos[0] > -1.7014117e38f;
            }
            if (strncasecmp(s, "ListenerVol", 11) == 0) floats_of(s + 11, "", &tc->lvol, 1);
            if (strncasecmp(s, "ControlPoint", 12) == 0 && tc->path_count < CAM_PATH &&
                floats_of(s, "ControlPoint", tc->path[tc->path_count], 3) == 3) {
                tc->path_count++;
            }
        }
    }
}

/* The fixed cameras the game creates when the file has none of that name (spec_cameras 1.2). */
static const LocalCam *vc_fixed(const VehCams *vc, const char *name) {
    static LocalCam fallback;
    int i;
    for (i = 0; vc && i < vc->count; i++) {
        if (strcasecmp(vc->cam[i].name, name) == 0) return &vc->cam[i];
    }
    memset(&fallback, 0, sizeof(fallback));
    str_copy(fallback.name, sizeof(fallback.name), name);
    fallback.fov[0] = 60.0f;
    fallback.fov[1] = 45.0f;
    fallback.clip[0] = 0.5f;
    fallback.clip[1] = 500.0f;
    fallback.lod = 1.0f;
    fallback.rate[0] = fallback.rate[1] = fallback.rate[2] = 360.0f;
    return &fallback;
}

const LocalCam *local_cam(const char *name) {
    return vc_fixed(g_vc, name);
}

/* Every LocalCam other than the four fixed names is an onboard camera, in file order, 32 at most. */
int onboard_count(void) {
    int i, n = 0;
    for (i = 0; i < g_vc->count; i++) n += !fixed_name(g_vc->cam[i].name);
    return n > 32 ? 32 : n;
}

const LocalCam *onboard_cam(int index) {
    int i, n = 0;
    for (i = 0; i < g_vc->count; i++) {
        if (!fixed_name(g_vc->cam[i].name) && n++ == index) return &g_vc->cam[i];
    }
    return 0;
}

/* Some .cam files carry NUL bytes in their header line (Barcelona_GP): they are read as blanks. */
static void read_file_into(const char *path, void (*parse)(const char *)) {
    uint8_t *text = 0;
    size_t size = 0, i;
    if (read_file(path, &text, &size)) {
        uint8_t *z = realloc(text, size + 1);
        if (z) {
            text = z;
            for (i = 0; i < size; i++) {
                if (!text[i]) text[i] = ' ';
            }
            text[size] = 0;
            parse((const char *)text);
        }
        free(text);
    }
}

static void parse_cockpit(const char *text) {
    char line[256];
    const char *p = text;
    VehCams *vc = g_parse_vc;
    while (*p && vc) {
        const char *s;
        p = line_of(p, line, sizeof(line));
        s = str_trim(line);
        if (strncasecmp(s, "Eyepoint", 8) == 0) vc->has_eyepoint |= floats_of(s, "Eyepoint", vc->eyepoint, 3);
        else if (strncasecmp(s, "CameraTarget", 12) == 0) vc->has_target |= floats_of(s, "CameraTarget", vc->target, 3);
        else if (strncasecmp(s, "TVOffset", 8) == 0) floats_of(s, "TVOffset", vc->tv_offset, 3);
        else if (strncasecmp(s, "MirrorPos", 9) == 0) vc->has_mirror |= floats_of(s, "MirrorPos", vc->mirror_pos, 3);
        else if (strncasecmp(s, "CockpitVibrationMag", 19) == 0 && floats_of(s, "CockpitVibrationMag", &vc->vib_mag, 1))
            vc->vib_mag *= 0.0001f;
    }
}

PLAT_THREAD_LOCAL char g_veh_value[96];

void veh_value(const char *veh_path, const char *key) {
    uint8_t *text = 0;
    size_t size = 0;
    g_veh_value[0] = 0;
    if (read_file(veh_path, &text, &size)) {
        char line[256];
        const char *p = (const char *)text;
        while (*p) {
            char *s, *eq;
            p = line_of(p, line, sizeof(line));
            s = str_trim(line);
            eq = strchr(s, '=');
            if (!eq) continue;
            *eq = 0;
            if (strcasecmp(str_trim(s), key) == 0) {
                char *v = str_trim(eq + 1);
                if (*v == '"') {
                    char *q;
                    v++;
                    q = strchr(v, '"');
                    if (q) *q = 0;
                }
                str_copy(g_veh_value, sizeof(g_veh_value), v);
                break;
            }
        }
        free(text);
    }
}

/* VEH Cameras= (default.cam in the vehicle tree when absent) and Cockpit=. CameraTarget defaults to Eyepoint. The
   cockpit info is the game's merged text (phys_cockpit_text: the file, the VEH itself when it names none that is found,
   then the CPIT= lines of the vehicle's upgrade levels; ai: an AI car's). */
void load_vehicle_cams(VehCams *vc, const char *veh_path, int ai) {
    char dir[PATH_CAP], path[PATH_CAP];
    char *text;
    memset(vc, 0, sizeof(*vc));
    if (!veh_path || !veh_path[0]) return;
    str_copy(vc->veh, sizeof(vc->veh), veh_path);
    vc->vib_mag = 0.00000060000002f; /* the reader's default */
    g_parse_vc = vc;
    parent_of(veh_path, dir, sizeof(dir));
    veh_value(veh_path, "Cameras");
    if (!g_veh_value[0]) str_copy(g_veh_value, sizeof(g_veh_value), "default.cam");
    if (walk_find(dir, g_veh_value, path, sizeof(path))) read_file_into(path, parse_cams);
    veh_value(veh_path, "Cockpit");
    if (!(g_veh_value[0] && walk_find(dir, g_veh_value, path, sizeof(path)))) path[0] = 0;
    if ((text = phys_cockpit_text(veh_path, ai, path, 0)) != 0) {
        parse_cockpit(text);
        free(text);
    }
    if (!vc->has_target) memcpy(vc->target, vc->eyepoint, sizeof(vc->target));
    if (!vc->has_mirror) {
        vc->mirror_pos[0] = vc->eyepoint[0];
        vc->mirror_pos[1] = vc->eyepoint[1] - 0.090000004f;
        vc->mirror_pos[2] = vc->eyepoint[2] - 0.94999999f;
    }
    /* The mirror at the car's load, from the default eye (no seat, no head) and the Rearview keys of that moment. */
    rv_mirror_shape(vc->eyepoint, vc->mirror_pos, settings_value("Rearview Width", 64.0f), settings_value("Rearview Height", 14.0f), &vc->mirror);
    g_parse_vc = 0;
}

/* Port tool ("carsurvey", apps_surveys.c apps_car_survey): a vehicle's cameras as its load reads them
   (load_vehicle_cams): its Cameras= value and the file found, its cockpit file, the cameras parsed, the eye point, the
   mirror's keys. */
size_t race_survey_cams(const char *veh_path, char *out, size_t cap) {
    char dir[PATH_CAP], path[PATH_CAP], cams[96], cockpit[96], cpath[PATH_CAP];
    VehCams *vc = calloc(1, sizeof(VehCams));
    size_t n;
    if (!cap) return 0;
    out[0] = 0;
    if (!vc) return 0;
    parent_of(veh_path, dir, sizeof(dir));
    veh_value(veh_path, "Cameras");
    str_copy(cams, sizeof(cams), g_veh_value);
    if (!g_veh_value[0]) str_copy(g_veh_value, sizeof(g_veh_value), "default.cam");
    if (!walk_find(dir, g_veh_value, path, sizeof(path))) path[0] = 0;
    veh_value(veh_path, "Cockpit");
    str_copy(cockpit, sizeof(cockpit), g_veh_value);
    if (!(g_veh_value[0] && walk_find(dir, g_veh_value, cpath, sizeof(cpath)))) cpath[0] = 0;
    load_vehicle_cams(vc, veh_path, 0);
    n = (size_t)snprintf(out, cap, "Cameras=%s -> %s; Cockpit=%s -> %s; %d cameras, eye point %.3f %.3f %.3f%s, MirrorPos %s",
                         cams[0] ? cams : "(none: default.cam)", path[0] ? path : "NOT FOUND", cockpit[0] ? cockpit : "(none)",
                         cockpit[0] ? (cpath[0] ? cpath : "NOT FOUND") : "-", vc->count, (double)vc->eyepoint[0], (double)vc->eyepoint[1],
                         (double)vc->eyepoint[2], vc->has_target ? ", a CameraTarget" : "", vc->has_mirror ? "given" : "from the eye point");
    free(vc);
    return n < cap ? n : cap - 1;
}

int race_vehicle_eye(const char *veh_path, int ai, float out[3]) {
    VehCams *vc = calloc(1, sizeof(VehCams));
    const LocalCam *ck = 0;
    int i, k, given;
    if (!vc) return 0;
    load_vehicle_cams(vc, veh_path, ai);
    for (i = 0; i < vc->count; i++)
        if (strcasecmp(vc->cam[i].name, "COCKPIT") == 0) ck = &vc->cam[i];
    given = vc->has_eyepoint || ck;
    if (given)
        for (k = 0; k < 3; k++) out[k] = vc->eyepoint[k] + (ck ? ck->pos[k] : 0.0f);
    free(vc);
    return given;
}

/* The track's .cam next to its GDB: TrackingCams first then StaticCams, each in file order. Position,
   ActivationLocation, ControlPoint and a set ListenerPos are stored negated. A path needs 4 points. */
static void load_track_cams(const char *gdb_path) {
    char dir[PATH_CAP], path[PATH_CAP], name[96];
    const char *slash = strrchr(gdb_path, '/');
    char *dot;
    int i, k;
    g_tcam_count = g_tcam_tracking = 0;
    g_tcam_cur = -1;
    parent_of(gdb_path, dir, sizeof(dir));
    str_copy(name, sizeof(name), slash ? slash + 1 : gdb_path);
    dot = strrchr(name, '.');
    if (!dot || (size_t)(dot - name) + 5 >= sizeof(name)) return;
    strcpy(dot, ".cam");
    g_parse_vc = 0;
    if (find_ci(dir, name, path, sizeof(path))) read_file_into(path, parse_cams);
    if (g_tcam_count > 0) {
        TrackCam *sorted = malloc(sizeof(TrackCam) * (size_t)g_tcam_count);
        int n = 0;
        if (!sorted) {
            g_tcam_count = 0;
            return;
        }
        for (k = 1; k >= 0; k--) {
            for (i = 0; i < g_tcam_count; i++) {
                if (g_tcam[i].tracking == k) sorted[n++] = g_tcam[i];
            }
            if (k == 1) g_tcam_tracking = n;
        }
        memcpy(g_tcam, sorted, sizeof(TrackCam) * (size_t)n);
        free(sorted);
    }
    for (i = 0; i < g_tcam_count; i++) {
        TrackCam *c = &g_tcam[i];
        for (k = 0; k < 3; k++) {
            int j;
            c->pos[k] = -c->pos[k];
            c->act[k] = -c->act[k];
            /* The camera manager negates the listener's point the camera gives, its ListenerPos as its position. */
            if (c->lpos_set) c->lpos[k] = -c->lpos[k];
            for (j = 0; j < c->path_count; j++) c->path[j][k] = -c->path[j][k];
        }
        if (c->path_count < 4) c->path_count = 0;
        memcpy(c->now, c->pos, sizeof(c->now));
        c->look[0] = c->ori[0];
        c->look[1] = c->ori[1];
    }
}

void load_cameras(const char *gdb_path, const char *veh_path) {
    load_vehicle_cams(&g_vc_player, veh_path, 0);
    g_vc_watch.veh[0] = 0;
    g_vc = &g_vc_player;
    load_track_cams(gdb_path);
}

/* Fov=(a, b): b is the vertical angle; the horizontal follows the view's aspect in pixels (Hor+, glview_begin_scene).
   Player file "Vertical FOV Angle", read bounded to 34..100 as the game reads it: 34 keeps the cam file's, anything else
   applies to every camera on the car (display.h; spec_pc_video 1.4, 3.1). */
float attached_vfov(const float fov[2]) {
    return display_attached_vfov(fov[1]);
}

static const int k_drive_cams[3] = {CAM_NOSE, CAM_COCKPIT, CAM_TV_COCKPIT};

/* "Starting View" 0 TV cockpit, 1 cockpit, 2 nosecam, 3 swingman, 4 track cameras in group 1 (the vehicle camera
   kept is then the swingman). Applied when the session loads and every time the player gets in (spec_cameras 1.3). */
void apply_starting_view(void) {
    int v = (int)settings_value("Starting View", 1);
    /* Forced Driving View in multiplayer, the player driving his own car: 1 keeps TV cockpit, cockpit or nosecam (else
       cockpit), 2 cockpit or nosecam (else cockpit), 3 the cockpit, 4 the track's cameras. */
    if (g_net_mode && g_net_forced_view > 0 && g_driving && !pl_ai()) {
        if (g_net_forced_view == 1 && v != 0 && v != 1 && v != 2) v = 1;
        else if (g_net_forced_view == 2 && v != 1 && v != 2) v = 1;
        else if (g_net_forced_view == 3) v = 1;
        else if (g_net_forced_view == 4) v = 4;
    }
    g_spectator = g_spec_pending = g_spec_presses = 0;
    g_drone = 0;
    g_lc_valid = 0;
    g_tcam_cur = -1;
    switch (v) {
    case 0: g_drive_k = 2; g_vcam = CAM_TV_COCKPIT; break;
    case 2: g_drive_k = 0; g_vcam = CAM_NOSE; break;
    case 3: g_drive_k = 1; g_vcam = CAM_SWINGMAN; break;
    case 4: g_drive_k = 1; g_vcam = CAM_SWINGMAN; break;
    default: g_drive_k = 1; g_vcam = CAM_COCKPIT; break;
    }
    g_camera = v == 4 && g_tcam_count > 0 ? CAM_TRACKSIDE : g_vcam;
    g_tmode = 1;
    g_tmask = 1;
}

void follow_set(int monitor) {
    int ai;
    if (g_no_player && (g_watch < 0 || g_watch >= ai_count() || !ai_present(g_watch))) {
        /* No car of our own: the field's first car present (the game's vehicle 0 of the session). */
        int i;
        for (i = 0; i < ai_count() && !ai_present(i); i++) {
        }
        g_watch = i < ai_count() ? i : -1;
    }
    ai = monitor || g_no_player ? g_watch : g_driving ? g_drive_watch : -1;
    if (g_test_watch >= 0 && g_test_watch < ai_count() && ai_present(g_test_watch)) ai = g_test_watch;
    if (g_test_watch == -2) {
        /* "watchcar=hub": the first AI car whose hub is moved (its history, a remote car's from its server too) */
        int i, w;
        for (i = 0; i < ai_count(); i++) {
            const HubEntry *e = ai_present(i) ? hub_hist_at(1 + i, g_clock) : 0;
            for (w = 0; e && w < 4 && !(e->set[w] > 0); w++) {
            }
            if (e && w < 4) {
                ai = i;
                break;
            }
        }
    }
    if (ai >= 0 && ai < ai_count()) {
        int laps;
        float best, prog, p[3], r[9];
        car_ai_pose(ai, g_fpos, g_frot);
        ai_timing(ai, &laps, &best, &prog, &g_fspeed);
        if (!car_ai_rival(ai, p, r, g_fvel)) memset(g_fvel, 0, sizeof(g_fvel));
        if (rp_on()) g_fspeed = sqrtf(g_fvel[0] * g_fvel[0] + g_fvel[1] * g_fvel[1] + g_fvel[2] * g_fvel[2]);
        g_follow_ai = ai;
    } else {
        float p[3], r[9];
        ReplayView v;
        player_shown(g_fpos, g_frot);
        g_fspeed = phys_speed();
        phys_body(p, r, g_fvel);
        if (rp_view(-1, &v)) {
            memcpy(g_fvel, v.vel, sizeof(g_fvel));
            g_fspeed = sqrtf(v.vel[0] * v.vel[0] + v.vel[1] * v.vel[1] + v.vel[2] * v.vel[2]);
        }
        g_follow_ai = -1;
    }
    if (g_test_watch == -3 && ai_sc_pose_shown(g_fpos, g_frot)) {
        /* "watchcar=sc" (port tool, the safety car's wheels' pictures): the views' car is the safety car once it is in
           the session, as the game draws it; no car of the field followed. */
        g_fspeed = 0;
        memset(g_fvel, 0, sizeof(g_fvel));
        g_follow_ai = -1;
    }
    if (g_follow_ai != g_last_follow) {
        /* Another car: its own .cam (the game reloads the onboard list), the attached camera snaps to it, and
           the onboard index is kept within the new list. The full-size paint of the car left goes. */
        g_last_follow = g_follow_ai;
        g_vc = &g_vc_player;
        if (g_follow_ai >= 0) {
            char veh[PATH_CAP];
            if (apps_ai_file(g_follow_ai, veh, sizeof(veh)) && veh[0]) {
                if (strcmp(g_vc_watch.veh, veh) != 0) load_vehicle_cams(&g_vc_watch, veh, 1);
                if (g_vc_watch.count > 0) g_vc = &g_vc_watch;
            }
        }
        if (g_onboard >= onboard_count()) g_onboard = onboard_count() > 0 ? onboard_count() - 1 : 0;
        g_lc_valid = 0;
        g_eye_valid = 0;
        if (g_follow_ai < 0) spin_focus_release();
    }
    ai_set_watch(monitor || g_drive_watch >= 0 ? g_follow_ai : -1);
}

void cam_point(const float local[3], float out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = g_fpos[k] + g_frot[k] * local[0] + g_frot[3 + k] * local[1] + g_frot[6 + k] * local[2];
}

void cam_dir(const float local[3], float out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = g_frot[k] * local[0] + g_frot[3 + k] * local[1] + g_frot[6 + k] * local[2];
}

static float cam_heading(void) {
    return sim_atan2f(g_frot[6], g_frot[8]);
}

/* ---------- track cameras (spec_cameras 2 and 3) ---------- */

/* MovementPath: cumulative chords from the first point; the useful length stops at the third from last point. */
static float path_length(const TrackCam *c) {
    float len = 0;
    int i;
    for (i = 1; i <= c->path_count - 3; i++) len += v3_dist(c->path[i], c->path[i - 1]);
    return len;
}

/* From the second point (t = 0) to the next-to-last (t = length). Chord i (P_i to P_i+1) carries the uniform
   Catmull-Rom piece on P_i .. P_i+3, which runs from P_i+1 to P_i+2. */
static void path_point(const TrackCam *c, float t, float out[3]) {
    int m = c->path_count, i, k;
    float l0 = 0;
    if (m < 4) {
        memcpy(out, c->pos, 3 * sizeof(float));
        return;
    }
    if (t < 0) {
        memcpy(out, c->path[1], 3 * sizeof(float));
        return;
    }
    if (t >= path_length(c)) {
        memcpy(out, c->path[m - 2], 3 * sizeof(float));
        return;
    }
    for (i = 0; i <= m - 4; i++) {
        float seg = v3_dist(c->path[i + 1], c->path[i]);
        if (t < l0 + seg || i == m - 4) {
            float u = seg > 1e-6f ? sim_fmaxf(0.0f, sim_fminf(1.0f, (t - l0) / seg)) : 0, u2 = u * u, u3 = u2 * u;
            float w0 = -u3 + 2.0f * u2 - u, w1 = 3.0f * u3 - 5.0f * u2 + 2.0f, w2 = -3.0f * u3 + 4.0f * u2 + u, w3 = u3 - u2;
            for (k = 0; k < 3; k++) {
                out[k] = 0.5f * (w0 * c->path[i][k] + w1 * c->path[i + 1][k] + w2 * c->path[i + 2][k] + w3 * c->path[i + 3][k]);
            }
            return;
        }
        l0 += seg;
    }
}

/* Aim point of the track cameras (spec_cameras 3.2): the followed car's position through a critically damped
   spring (sqrt 10 rad/s) with a 0.8 m dead zone, a lateral lead and a push away from the camera's foot. */
static float g_aim_s[3], g_aim_w[3], g_aim_f[3], g_aim_pp[3], g_aim_vp[3];
static int g_aim_car = -3;

static void aim_update(float dt) {
    float p[3], v[3], e[3], acc[3], lead[3], dv[3];
    float adt = fabsf(dt), along, an;
    int k;
    memcpy(p, g_fpos, sizeof(p));
    memcpy(v, g_fvel, sizeof(v));
    if (g_tcam_cur >= 0) {
        /* Within 0.1 |V| of the camera's foot, the point is pushed out radially by about 0.1 |V| m. */
        const float *c = g_tcam[g_tcam_cur].now;
        float dx = p[0] - c[0], dz = p[2] - c[2], d2 = dx * dx + dz * dz, vv = v3_dot(v, v);
        if (sqrtf(d2) < 0.1f * sqrtf(vv)) {
            float f = sqrtf(0.01f * vv / (d2 + 0.001f));
            p[0] += dx * f;
            p[2] += dz * f;
        }
    }
    for (k = 0; k < 3; k++) {
        e[k] = g_frot[k];
        dv[k] = v[k] - g_aim_vp[k];
    }
    along = v3_dot(e, dv);
    for (k = 0; k < 3; k++) acc[k] = adt > 1e-6f ? e[k] * along / adt : 0;
    an = sqrtf(v3_dot(acc, acc));
    for (k = 0; k < 3; k++) lead[k] = 1.1f * (an > 60.0f ? acc[k] * 60.0f / an : acc[k]);
    if (g_aim_car != g_follow_ai) {
        g_aim_car = g_follow_ai;
        memcpy(g_aim_s, p, sizeof(p));
        memcpy(g_aim_w, v, sizeof(v));
        memset(g_aim_f, 0, sizeof(g_aim_f));
    } else if (adt > 0) {
        int n = (int)(100.0f * adt) + 1, j;
        float tau = dt / (float)n, at = fabsf(tau);
        for (j = 1; j <= n; j++) {
            float pj[3], vj[3], err[3], len, dw[3], keep;
            for (k = 0; k < 3; k++) {
                pj[k] = g_aim_pp[k] + (p[k] - g_aim_pp[k]) * (float)j / (float)n;
                vj[k] = g_aim_vp[k] + (v[k] - g_aim_vp[k]) * (float)j / (float)n;
                err[k] = pj[k] - g_aim_s[k];
            }
            len = sqrtf(v3_dot(err, err));
            if (len > 25.0f) {
                memcpy(g_aim_s, p, sizeof(p));
                memcpy(g_aim_w, v, sizeof(v));
                break;
            }
            keep = len > 1e-6f ? sim_fmaxf(0.0f, len - 0.8f) / len : 0;
            for (k = 0; k < 3; k++) {
                err[k] *= keep;
                g_aim_f[k] += 10.0f * at * (lead[k] - g_aim_f[k]);
                dw[k] = 10.0f * tau * err[k] + 2.0f * 3.16227766f * at * (vj[k] - g_aim_w[k]) + at * g_aim_f[k];
                g_aim_s[k] += tau * (g_aim_w[k] + 0.5f * dw[k]);
                g_aim_w[k] += dw[k];
            }
        }
    }
    memcpy(g_aim_pp, p, sizeof(p));
    memcpy(g_aim_vp, v, sizeof(v));
}

static int group_has(int bits) {
    int i;
    for (i = 0; i < g_tcam_count; i++) {
        if (g_tcam[i].groups & bits) return 1;
    }
    return 0;
}

/* Least |p - A|^2 - R^2 among the cameras of the current group mask: TrackingCams then StaticCams, the first
   on a tie. No radius test: a camera is always chosen. -1 when the mask holds none (the current one stays). */
static int tcam_pick_at(const float p[3]) {
    float best = 1e30f;
    int i, pick = -1;
    for (i = 0; i < g_tcam_count; i++) {
        const TrackCam *c = &g_tcam[i];
        float d = v3_dist(p, c->act), f = d * d - c->act_radius * c->act_radius;
        if (!(c->groups & g_tmask)) continue;
        if (f < best) {
            best = f;
            pick = i;
        }
    }
    return pick;
}

/* The followed car's camera. */
static int tcam_pick(void) {
    return tcam_pick_at(g_fpos);
}

int tcam_ahead_places(float out[2][3]) {
    static const float k_ahead_s[] = {1, 2, 3, 4, 6, 8};
    int now, k, a, n = 0;
    if (g_tcam_count <= 0 || (now = tcam_pick()) < 0) return 0;
    memcpy(out[n++], g_tcam[now].pos, sizeof(out[0]));
    for (k = 0; k < (int)(sizeof(k_ahead_s) / sizeof(k_ahead_s[0])); k++) {
        float p[3];
        int next;
        for (a = 0; a < 3; a++) p[a] = g_fpos[a] + g_fvel[a] * k_ahead_s[k];
        next = tcam_pick_at(p);
        if (next >= 0 && next != now) {
            memcpy(out[n++], g_tcam[next].pos, sizeof(out[0]));
            break;
        }
    }
    return n;
}

void tcam_activate(int i) {
    TrackCam *c;
    if (i < 0 || i >= g_tcam_count) return;
    c = &g_tcam[i];
    g_tcam_cur = i;
    if (c->tracking) {
        g_tc_t = 0;
        g_tc_dir = 1;
        g_tc_path_init = 0;
        c->look[0] = c->ori[0];
        c->look[1] = c->ori[1];
        g_tc_reset = 1;
    }
}

/* Flags1 & 4 on a StaticCam: a car passing within 15.8 m at more than 35 m/s shakes it. */
static void tcam_shake(float dt) {
    TrackCam *c = g_tcam_cur >= 0 ? &g_tcam[g_tcam_cur] : 0;
    float best = -1, adt = fabsf(dt);
    int i, k;
    if (!c || c->tracking || !(c->flags & 4)) return;
    {
        float p[3], r[9], v[3];
        phys_body(p, r, v);
        if (g_driving) {
            float d2 = (p[0] - c->now[0]) * (p[0] - c->now[0]) + (p[1] - c->now[1]) * (p[1] - c->now[1]) + (p[2] - c->now[2]) * (p[2] - c->now[2]);
            if (d2 < 250.0f && v3_dot(v, v) > 1225.0f) best = d2;
        }
        for (i = 0; best < 0 && i < ai_count(); i++) {
            if (car_ai_rival(i, p, r, v)) {
                float d2 = (p[0] - c->now[0]) * (p[0] - c->now[0]) + (p[1] - c->now[1]) * (p[1] - c->now[1]) + (p[2] - c->now[2]) * (p[2] - c->now[2]);
                if (d2 < 250.0f && v3_dot(v, v) > 1225.0f) best = d2;
            }
        }
    }
    if (best >= 0) {
        float kappa = 1.0f - best / 250.0f, amp = sim_fminf(0.5f, 0.5f * kappa * adt) * adt;
        if (!c->shake_on) {
            c->shake_base[0] = c->look[0];
            c->shake_base[1] = c->look[1];
            c->shake_on = 1;
        }
        for (k = 0; k < 2; k++) c->look[k] = c->shake_base[k] + ((game_rand() & 1) ? amp : -amp);
    } else if (c->shake_on) {
        c->look[0] = c->shake_base[0];
        c->look[1] = c->shake_base[1];
        c->shake_on = 0;
    }
}

/* The current TrackingCam: along its path, then aimed at the smoothed point (TrackingRate 0 = at once). */
static void tcam_update(float dt) {
    TrackCam *c = g_tcam_cur >= 0 ? &g_tcam[g_tcam_cur] : 0;
    float adt = fabsf(dt), aim[3], d[3], dist, pitch, head;
    int k;
    if (!c) return;
    if (!c->tracking) {
        if (!c->shake_on) {
            c->look[0] = c->ori[0];
            c->look[1] = c->ori[1];
        }
        memcpy(c->now, c->pos, sizeof(c->now));
        return;
    }
    if (c->path_count >= 4) {
        float len = path_length(c);
        if (c->flags & 2) {
            if (!g_tc_path_init) {
                float a[3], b[3];
                path_point(c, 0, a);
                path_point(c, len, b);
                g_tc_dir = v3_dist(g_aim_s, b) < v3_dist(g_aim_s, a) ? -1 : 1;
                g_tc_t = g_tc_dir < 0 ? len : 0;
                g_tc_path_init = 1;
            } else {
                g_tc_t += c->move_rate * sqrtf(v3_dot(g_fvel, g_fvel)) * (float)g_tc_dir * adt;
            }
        } else {
            g_tc_t += c->move_rate * adt;
            g_tc_path_init = 1;
        }
        g_tc_t = sim_fmaxf(0.0f, sim_fminf(len, g_tc_t));
        path_point(c, g_tc_t, c->now);
    } else {
        memcpy(c->now, c->pos, sizeof(c->now));
    }
    v3_add(aim, g_aim_s, c->offset);
    for (k = 0; k < 3; k++) d[k] = aim[k] - c->now[k];
    dist = sim_fmaxf(0.001f, sqrtf(v3_dot(d, d)));
    for (k = 0; k < 3; k++) d[k] /= dist;
    c->zoom = (c->flags & 1) ? sim_fmaxf(0.1f, sim_fminf(1.0f, 35.0f / dist)) : 1.0f;
    track_cam_angles(d, &pitch, &head);
    if (g_tc_reset || c->track_rate <= 0) {
        c->look[0] = pitch;
        c->look[1] = head;
        g_tc_reset = 0;
    } else {
        int n = (int)(512.0f * adt) + 1;
        float kk = c->track_rate * adt / (float)n;
        if (kk >= 1.0f) {
            c->look[0] = pitch;
            c->look[1] = head;
        } else {
            /* Spherical blend of the view direction by s = 1 - (1 - k)^n. */
            float s = 1.0f - sim_powf(1.0f - kk, (float)n), a[3], th, r[3];
            track_cam_dir(c->look[0], c->look[1], a);
            th = sim_acosf(sim_fmaxf(-1.0f, sim_fminf(1.0f, v3_dot(a, d))));
            if (th > 1e-5f) {
                float sa = sim_sinf((1.0f - s) * th) / sim_sinf(th), sb = sim_sinf(s * th) / sim_sinf(th);
                for (k = 0; k < 3; k++) r[k] = sa * a[k] + sb * d[k];
                track_cam_angles(r, &c->look[0], &c->look[1]);
            }
        }
    }
}

static int followed_laps(void) {
    if (g_follow_ai >= 0) {
        int laps = 0;
        float best, prog, speed;
        ai_timing(g_follow_ai, &laps, &best, &prog, &speed);
        return laps;
    }
    return g_lap;
}

/* Next trackside mode after m: 1 -> 2 -> 4 -> 8 -> CYCLE (9) -> 1, skipping the groups 2, 4, 8 with no camera. */
static int next_tmode(int m) {
    static const int order[5] = {1, 2, 4, 8, 9};
    int i, k;
    for (i = 0; i < 5 && order[i] != m; i++) {
    }
    for (k = 1; k <= 5; k++) {
        int n = order[(i + k) % 5];
        if (n == 1 || n == 9 || group_has(n)) return n;
    }
    return 1;
}

static void say_tmode(void);

/* Every step while the view is on the track's cameras (spec_cameras 2, 3.1). */
static void trackside_step(float dt) {
    int laps;
    if (g_tcam_count <= 0) return;
    /* CYCLE: the group mask moves on at each line crossing of the followed car. */
    laps = followed_laps();
    if (g_tmode == 9 && g_tcycle_laps >= 0 && laps != g_tcycle_laps && group_has(2 | 4 | 8)) {
        int m = g_tmask;
        do {
            m = m >= 8 ? 1 : m << 1;
        } while (m != 1 && !group_has(m));
        if (m != g_tmask) {
            g_tmask = m;
            if (g_tcam_cur >= 0) tcam_activate(g_tcam_cur);
        }
    }
    g_tcycle_laps = laps;
    if (g_cam_held) {
        /* The script's camera stays. */
    } else if (g_spectator) {
        if (g_spec_pending) {
            g_spec_pending = 0;
            if (g_spec_presses <= 1) {
                int p = tcam_pick();
                if (p >= 0 && p != g_tcam_cur) tcam_activate(p);
            } else if (g_tcam_tracking > 0) {
                /* The next TrackingCam in file order. From a StaticCam its rank among the StaticCams is used. */
                int r = g_tcam_cur < 0 ? -1 : g_tcam_cur < g_tcam_tracking ? g_tcam_cur : g_tcam_cur - g_tcam_tracking;
                tcam_activate((r + 1) % g_tcam_tracking);
            }
        }
    } else {
        int p = tcam_pick();
        if (p >= 0 && p != g_tcam_cur) tcam_activate(p);
    }
    if (g_tcam_cur < 0) tcam_activate(0);
    tcam_shake(dt);
    aim_update(dt);
    if (!g_spectator) tcam_update(dt);
}

void trackside_view(float *eye, float *target, float *fov) {
    const TrackCam *c;
    float d[3];
    int k;
    if (g_tcam_cur < 0) trackside_step(0);
    c = &g_tcam[g_tcam_cur < 0 ? 0 : g_tcam_cur];
    memcpy(eye, c->now, 3 * sizeof(float));
    track_cam_dir(c->look[0], c->look[1], d);
    for (k = 0; k < 3; k++) target[k] = eye[k] + d[k] * 10.0f;
    /* Fov=(a, b): b is the vertical angle, a follows the picture's aspect; Flags1 & 1 zooms. */
    *fov = c->fov[1] * (c->flags & 1 ? c->zoom : 1.0f);
}

/* ---------- vehicle cameras (spec_cameras 4) ---------- */

static int swingman_barred(void);

/* The car-frame direction of an attached camera: heading 0 looks ahead (-z), positive heading turns to +x
   (left), positive pitch up; the bank turns the up vector about that direction. */
/* Car-frame rotation of a rotation vector (axis x angle), applied to v. */
static void rotate_by(const float r[3], const float v[3], float out[3]) {
    float a = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]), k[3], kv[3], d;
    int i;
    if (a < 1e-9f) {
        memcpy(out, v, 3 * sizeof(float));
        return;
    }
    for (i = 0; i < 3; i++) k[i] = r[i] / a;
    v3_cross(kv, k, v);
    d = v3_dot(k, v);
    for (i = 0; i < 3; i++) out[i] = v[i] * sim_cosf(a) + kv[i] * sim_sinf(a) + k[i] * d * (1.0f - sim_cosf(a));
}

/* Driver's head (spec_reglages C.3): on the player's own cockpit view only, its displacement and rotation. */
int head_now(int cam, float dp[3], float dr[3]) {
    if (cam != CAM_COCKPIT || g_follow_ai >= 0 || !g_driving) {
        memset(dp, 0, 3 * sizeof(float));
        memset(dr, 0, 3 * sizeof(float));
        return 0;
    }
    return phys_head_offset(dp, dr);
}

static void attached_axes(const LocalCam *c, float f[3], float u[3]) {
    float p = c->ori[0] + g_look_pitch, h = c->ori[1] - g_look_yaw, b = c->ori[2];
    float fl[3], ul[3], rl[3], u0[3], dp[3], dr[3];
    int k;
    fl[0] = sim_cosf(p) * sim_sinf(h);
    fl[1] = sim_sinf(p);
    fl[2] = -sim_cosf(p) * sim_cosf(h);
    u0[0] = -sim_sinf(p) * sim_sinf(h);
    u0[1] = sim_cosf(p);
    u0[2] = sim_sinf(p) * sim_cosf(h);
    v3_cross(rl, fl, u0);
    for (k = 0; k < 3; k++) ul[k] = u0[k] * sim_cosf(b) + rl[k] * sim_sinf(b);
    /* The cockpit's base orientation turns with the head, and with the cockpit's vibration (spec_retros_cockpit 6, 7:
       the car, then the head, then the vibration, then OrientationOffset). */
    if (c == local_cam("COCKPIT") && view_cam() == CAM_COCKPIT) {
        float t[3];
        rotate_by(g_vib_rot, fl, t);
        memcpy(fl, t, sizeof(t));
        rotate_by(g_vib_rot, ul, t);
        memcpy(ul, t, sizeof(t));
        if (head_now(view_cam(), dp, dr)) {
            rotate_by(dr, fl, t);
            memcpy(fl, t, sizeof(t));
            rotate_by(dr, ul, t);
            memcpy(ul, t, sizeof(t));
        }
    }
    cam_dir(fl, f);
    cam_dir(ul, u);
}

/* World angles of a view: pitch = asin(f.y), heading = atan2(f.x, f.z), bank from the level up vector. */
static void level_up(float pitch, float head, float u0[3]) {
    u0[0] = -sim_sinf(pitch) * sim_sinf(head);
    u0[1] = sim_cosf(pitch);
    u0[2] = -sim_sinf(pitch) * sim_cosf(head);
}

static void view_dir(float pitch, float head, float f[3]) {
    f[0] = sim_cosf(pitch) * sim_sinf(head);
    f[1] = sim_sinf(pitch);
    f[2] = sim_cosf(pitch) * sim_cosf(head);
}

static void attached_target(const LocalCam *c, float out[3]) {
    float f[3], u[3], u0[3], r0[3];
    attached_axes(c, f, u);
    out[0] = sim_asinf(sim_fmaxf(-1.0f, sim_fminf(1.0f, f[1])));
    out[1] = sim_atan2f(f[0], f[2]);
    level_up(out[0], out[1], u0);
    v3_cross(r0, f, u0);
    out[2] = sim_atan2f(v3_dot(u, r0), v3_dot(u, u0));
}

const LocalCam *attached_cam(int cam) {
    return cam == CAM_COCKPIT ? local_cam("COCKPIT") : cam == CAM_NOSE ? local_cam("NOSECAM") : cam == CAM_TV_COCKPIT ? local_cam("TVCOCKPIT") : onboard_cam(g_onboard);
}

/* A vehicle camera's far plane (spec_reglages 4.1): CamMan::Init puts the far plane of the scene's view MAINVIEW into
   the cameras of every vehicle loaded and of the camera set, each keeping only its own near plane; the .cam's far plane
   stays only in a scene without that view. Auto Detail Framerate's f applies on top. */
float vehicle_cam_far(const LocalCam *c) {
    float f = track_main_view_far();
    return f > 0.0f ? f : c->clip[1];
}

int view_cam(void) {
    return g_camera == CAM_SWINGMAN && swingman_barred() ? CAM_TV_COCKPIT : g_camera;
}

/* OrientationRate per axis (1/s): an exponential approach, snapped when the camera becomes current. A pitch or
   heading rate of 0 freezes that angle; a bank rate of 0 keeps the horizon level. */
static void attached_step(float dt) {
    int cam = view_cam(), k;
    const LocalCam *c;
    float target[3];
    if (cam != CAM_COCKPIT && cam != CAM_NOSE && cam != CAM_TV_COCKPIT && cam != CAM_ONBOARD) return;
    c = attached_cam(cam);
    if (!c) return;
    attached_target(c, target);
    if (!g_lc_valid) {
        memcpy(g_lc_ang, target, sizeof(g_lc_ang));
        g_lc_valid = 1;
    } else {
        for (k = 0; k < 3; k++) {
            if (c->rate[k] > 0) g_lc_ang[k] = wrap_pi(smooth_angle(g_lc_ang[k], target[k], c->rate[k], dt));
        }
    }
    if (c->rate[2] <= 0) g_lc_ang[2] = 0;
}

/* Base point: Eyepoint for the cockpit, CameraTarget + TVOffset for the TV cockpit, CameraTarget otherwise;
   then PositionOffset in the car frame, and Radius back along the view. */
void attached_view(int cam, float eye[3], float target[3], float up[3]) {
    const LocalCam *c = attached_cam(cam);
    float local[3], f[3], u0[3], r0[3];
    int k;
    if (!c) c = local_cam("COCKPIT");
    if (!g_lc_valid) attached_step(0);
    if (cam == CAM_COCKPIT) {
        /* Eyepoint moved by the head and the seat (Seat Adjustment Up and Aft), then PositionOffset turned with the
           head and the vibration (spec_retros_cockpit 7). */
        float dp[3], dr[3], off[3], off0[3], eye0[3];
        head_now(cam, dp, dr);
        rotate_by(g_vib_rot, c->pos, off0);
        rotate_by(dr, off0, off);
        v3_add(eye0, g_eyepoint, dp);
        /* The seat (spec_commandes 8): (0, Up, Aft) in the car's axes. */
        eye0[1] += g_seat[1];
        eye0[2] += g_seat[0];
        v3_add(local, eye0, off);
    } else if (cam == CAM_TV_COCKPIT) {
        float base[3];
        v3_add(base, g_cam_target, g_tv_offset);
        v3_add(local, base, c->pos);
    } else {
        v3_add(local, g_cam_target, c->pos);
    }
    view_dir(g_lc_ang[0], g_lc_ang[1], f);
    level_up(g_lc_ang[0], g_lc_ang[1], u0);
    v3_cross(r0, f, u0);
    for (k = 0; k < 3; k++) up[k] = u0[k] * sim_cosf(g_lc_ang[2]) + r0[k] * sim_sinf(g_lc_ang[2]);
    /* Glances after the OrientationRate smoothing, in the camera's frame: heading toward the picture's right,
       then pitch up, then roll (the top toward the right). They turn the view about the eye. */
    if (g_glance[0] != 0 || g_glance[1] != 0 || g_glance[2] != 0) {
        float r[3], f1[3], r1[3], f2[3], u1[3];
        float cy = sim_cosf(g_glance[1]), sy = sim_sinf(g_glance[1]), cp = sim_cosf(g_glance[0]), sp = sim_sinf(g_glance[0]);
        float cr = sim_cosf(g_glance[2]), sr = sim_sinf(g_glance[2]);
        v3_cross(r, up, f);
        for (k = 0; k < 3; k++) {
            f1[k] = f[k] * cy + r[k] * sy;
            r1[k] = r[k] * cy - f[k] * sy;
        }
        for (k = 0; k < 3; k++) {
            f2[k] = f1[k] * cp + up[k] * sp;
            u1[k] = up[k] * cp - f1[k] * sp;
        }
        for (k = 0; k < 3; k++) {
            f[k] = f2[k];
            up[k] = u1[k] * cr + r1[k] * sr;
        }
    }
    cam_point(local, eye);
    /* The cockpit's vibration moves the eye along the world's axes (spec_retros_cockpit 6). */
    if (cam == CAM_COCKPIT) v3_add(eye, eye, g_vib_world);
    for (k = 0; k < 3; k++) {
        eye[k] -= c->radius * f[k];
        target[k] = eye[k] + f[k] * 10.0f;
    }
}

/* ---------- the five camera commands (spec_cameras 1) ---------- */

void set_vehicle_view(int cam) {
    if (cam != g_camera) {
        g_lc_valid = 0;
        g_eye_valid = 0;
    }
    g_camera = cam;
    g_vcam = cam;
    if (cam == CAM_NOSE) g_drive_k = 0;
    else if (cam == CAM_COCKPIT) g_drive_k = 1;
    else if (cam == CAM_TV_COCKPIT) g_drive_k = 2;
}

/* The free view on or off: angles, speeds and offsets back to zero, the field of view the camera's. */
void free_view_set(int on) {
    g_free = on;
    memset(g_free_ang, 0, sizeof(g_free_ang));
    memset(g_free_spd, 0, sizeof(g_free_spd));
    memset(g_free_off, 0, sizeof(g_free_off));
    g_free_zoom = 1.0f;
}

/* Leaving the spectator mode: Driving, Onboard, Swingman, Tracking and the watched car's commands turn the free view
   off too (spec_commandes 10.4). */
void leave_spectator(void) {
    g_spectator = g_spec_pending = g_spec_presses = 0;
    g_drone = 0;
    free_view_set(0);
}

/* The drone camera flies (port choice ~Drone Camera): set by its command, in the spectator mode on the track's cameras;
   any other camera ends it. */
int drone_on(void) {
    return g_drone && g_spectator && g_camera == CAM_TRACKSIDE;
}

int race_free_view(void) {
    return g_free || drone_on();
}

/* The lens the drone camera takes behind the car: the swingman's. */
static float drone_return_fov(void) {
    const LocalCam *c = local_cam("SWINGMAN");
    return c ? attached_vfov(c->fov) : 0.0f;
}

/* The drone camera started from the view shown last (prepare_view: g_dv_*), or, before any, from behind the watched car. */
static void drone_begin(void) {
    if (!g_dv_ok) {
        float b[3] = {g_frot[6], 0.0f, g_frot[8]}, len = sqrtf(b[0] * b[0] + b[2] * b[2]);
        int k;
        if (len < 1e-4f) b[0] = 0, b[2] = len = 1.0f;
        for (k = 0; k < 3; k++) {
            g_dv_eye[k] = g_fpos[k] + b[k] / len * 7.0f + (k == 1 ? 2.2f : 0.0f);
            g_dv_target[k] = g_fpos[k] + (k == 1 ? 0.6f : 0.0f);
            g_dv_up[k] = k == 1 ? 1.0f : 0.0f;
            g_dv_vel[k] = 0;
        }
        g_dv_fov = drone_return_fov();
    }
    drone_start(g_dv_eye, g_dv_target, g_dv_up, g_dv_fov, g_dv_vel);
}

/* Spectator Cameras with ~Drone Camera: the drone in place of the track's spectator cameras, track cameras or not. The
   first press starts it at the view shown (no cut), the next ones bring it back behind the watched car. */
void press_drone(void) {
    if (drone_on()) {
        drone_return(drone_return_fov());
        return;
    }
    if (g_camera != CAM_TRACKSIDE) {
        g_tmode = 1;
        g_tmask = 1;
    }
    g_spectator = 1;
    g_spec_presses = g_spec_pending = 0;
    free_view_set(0);
    g_camera = CAM_TRACKSIDE;
    g_drone = 1;
    drone_begin();
}

/* Driving Cameras: cockpit -> TV cockpit -> nosecam; from the swingman or an onboard, back to the last of them.
   From the track's cameras the same rule applies to the vehicle camera kept. Not while looking back. */
void press_driving(void) {
    int base = g_camera == CAM_TRACKSIDE ? g_vcam : g_camera;
    if (g_rear_look && g_camera != CAM_TRACKSIDE) return;
    leave_spectator();
    if (base == CAM_NOSE || base == CAM_COCKPIT || base == CAM_TV_COCKPIT) g_drive_k = (g_drive_k + 1) % 3;
    g_lc_valid = 0;
    set_vehicle_view(k_drive_cams[g_drive_k]);
}

/* Onboard Cameras: on an onboard, the next one (back to the first after the last); otherwise the last used. */
void press_onboard(void) {
    int n = onboard_count();
    if (n <= 0) return;
    leave_spectator();
    if (g_camera == CAM_ONBOARD) g_onboard = (g_onboard + 1) % n;
    else if (g_onboard >= n) g_onboard = n - 1;
    g_lc_valid = 0;
    set_vehicle_view(CAM_ONBOARD);
}

static int followed_in_lane(void);

/* Swingman Camera: one camera; pressing it again does nothing. With "Allow Swingman in Pitlane" off a watched
   car in the pit lane refuses it (ours shows the TV cockpit until it leaves the lane). */
void press_swingman(void) {
    if (g_camera == CAM_SWINGMAN && !g_spectator) return;
    if (g_follow_ai >= 0 && followed_in_lane() && settings_value("Allow Swingman in Pitlane", 1) < 0.5f) return;
    leave_spectator();
    set_vehicle_view(CAM_SWINGMAN);
}

/* Spectator Cameras: the track's TrackingCams with the view held still; the first press picks as the automatic
   choice would, each further press steps to the next TrackingCam in file order. */
void press_spectator(void) {
    if (port_on(PORT_DRONE_CAMERA)) {
        press_drone();
        return;
    }
    if (g_tcam_count <= 0) return;
    if (!g_spectator) {
        g_spectator = 1;
        g_spec_presses = 0;
        free_view_set(1);
    }
    g_spec_presses++;
    g_spec_pending = 1;
    if (g_camera != CAM_TRACKSIDE) {
        g_camera = CAM_TRACKSIDE;
        g_tmode = 1;
        g_tmask = 1;
    }
}

/* The group's message: "Trackside Camera Group" through the dictionary, at most 70 bytes of it, the messages holding it
   taken out, then " 1", " 2", " 3" or " 4" for the groups 1, 2, 4 and 8 (the exe's own texts), any other mode a space
   and "CYCLE" through the dictionary; level 3. */
static void say_tmode(void) {
    static const char *const k_group[9] = {0, " 1", " 2", 0, " 3", 0, 0, 0, " 4"};
    char text[96];
    size_t n;
    snprintf(text, 71, "%s", lang_tr("Trackside Camera Group"));
    hud_message_remove_containing(text);
    n = strlen(text);
    if (g_tmode >= 1 && g_tmode <= 8 && k_group[g_tmode]) str_copy(text + n, sizeof(text) - n, k_group[g_tmode]);
    else snprintf(text + n, sizeof(text) - n, " %s", lang_tr("CYCLE"));
    say(text);
}

/* Tracking Cameras: every TrackingCam and StaticCam of the group, chosen by the car's position. From another
   view: group 1 with DefaultScoring Trackside1First, else CYCLE. Pressed again: the next group, when the file
   puts cameras in groups 2-4; otherwise nothing (the choice already runs every frame). */
void press_tracking(void) {
    int was_track = g_camera == CAM_TRACKSIDE;
    if (g_tcam_count <= 0) return;
    leave_spectator();
    if (was_track) {
        if (group_has(2 | 4 | 8)) {
            g_tmode = next_tmode(g_tmode);
            g_tmask = g_tmode == 9 ? 1 : g_tmode;
            if (g_tcam_cur >= 0) tcam_activate(g_tcam_cur);
            say_tmode();
        }
        return;
    }
    g_camera = CAM_TRACKSIDE;
    g_tmode = scoring("Trackside1First", 0) != 0 ? 1 : 9;
    g_tmask = 1;
    g_tcycle_laps = -1;
    g_tcam_cur = -1;
    if (group_has(2 | 4 | 8)) say_tmode();
}

/* The trackside cameras taken without a press: their first mode, no message. */
void enter_trackside(void) {
    if (g_tcam_count <= 0 || g_camera == CAM_TRACKSIDE) return;
    leave_spectator();
    g_camera = CAM_TRACKSIDE;
    g_tmode = scoring("Trackside1First", 0) != 0 ? 1 : 9;
    g_tmask = 1;
    g_tcycle_laps = -1;
    g_tcam_cur = -1;
}

void reset_timing(void) {
    g_lap = 0;
    g_lap_start = -1.0f;
    g_last_lap = 0;
    g_sector[0] = g_sector[1] = 0;
    g_cur_sector = 0;
    g_line_clock = -1.0f;
    memset(g_split_now, 0, sizeof(g_split_now));
}

/* The current view's own motion: track camera choice and aim on the frame's game time dt (dt_s), swingman orbit,
   attached camera smoothing and the glances on its real time real (dt_r: the vehicle's cameras' update and the glances
   take that one; spec_cameras 4.3, 8, spec_reglages C 2.1). */
void cameras_step(float dt, float real) {
    g_frame_time += fabsf(dt);
    glance_step(real);
    if (g_camera == CAM_TRACKSIDE) {
        trackside_step(dt);
    } else if (view_cam() == CAM_SWINGMAN) {
        swingman_step(real);
    } else {
        attached_step(real);
    }
}

/* The frame's real time for the cameras when a test steps by a fixed count ("steps=N": the frames' own N/60 s, as
   race_commands_frame takes them), 0 to measure it (race_test_camera_frame). */
static float g_cam_real_fixed;

void race_test_camera_frame(float real) {
    g_cam_real_fixed = real;
}

/* A step's time for the cameras: the game moves them once a frame (cameras_frame), never inside its steps. */
void cameras_pending(float dt) {
    g_cam_pending += dt;
}

/* While a replay plays, the track's cameras move by the replay's own time (dt_s is the replay's step, its size for the
   path and the zoom, signed for the aim, backward while rewinding): the replay clock's change since before. */
void cameras_replay_pending(double before) {
    g_cam_pending += (float)(replay_time() - before);
}

/* The lead of the followed car's drawn pose past the state of its steps: the frame's (race_set_display_lead) when the
   drawing carries it to the frame's clock (car_ai_pose, player_shown), 0 for a replayed pose (drawn as the replay has
   it). */
float follow_lead(void) {
    ReplayView v;
    return rp_view(g_follow_ai >= 0 ? g_follow_ai : -1, &v) ? 0.0f : g_shown_lead;
}

/* The game's camera tick (called once a frame): after the frame's steps and after every vehicle is posed at the frame's
   game clock, before the effects and the views. The view reads the watched car where it is drawn: its graphics pose
   (vehicle + 0xAB4: the trackside aim and choice, the vehicle's cameras). The track's cameras move by the frame's game
   time (the replay's while one plays): here the time the steps covered since the last tick plus the change of the drawn
   pose's lead, i.e. the change of the drawn clock, 0.5 s at most as the game's frame. The vehicle's cameras and the
   glances move by the frame's real time (measured between two ticks). */
/* Forced Driving View, each frame: in multiplayer, the player driving his own car (not the AI) and the view on it, a
   camera the server's rule does not allow is replaced by the starting view under the rule and "Forced Driving View:"
   with the views it allows is said: 1 the TV cockpit, the nosecam or the cockpit; 2 the nosecam or the cockpit (from
   the TV cockpit with the cockpit as starting view, the nosecam); 3 the cockpit; 4 the track's cameras only. */
static void forced_view_frame(void) {
    int f = g_net_forced_view, bad = 0;
    char text[128];
    if (!g_active || !g_net_mode || f <= 0 || !g_driving || pl_ai() || g_spectator || g_rp_replay_mode) return;
    if (f == 1) bad = !(g_camera == CAM_COCKPIT || g_camera == CAM_NOSE || g_camera == CAM_TV_COCKPIT);
    else if (f == 2) bad = !(g_camera == CAM_COCKPIT || g_camera == CAM_NOSE);
    else if (f == 3) bad = g_camera != CAM_COCKPIT;
    else if (f == 4) bad = g_camera != CAM_TRACKSIDE && g_tcam_count > 0;
    if (!bad) return;
    if (f == 2 && g_camera == CAM_TV_COCKPIT && (int)settings_value("Starting View", 1) == 1) {
        g_drive_k = 0;
        g_vcam = CAM_NOSE;
        g_camera = CAM_NOSE;
    } else {
        apply_starting_view();
    }
    snprintf(text, sizeof(text), "%s ", lang_tr("Forced Driving View:"));
    if (f == 1) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s, ", lang_tr("TV Cockpit"));
    if (f == 1 || f == 2) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s, ", lang_tr("Nose"));
    if (f >= 1 && f <= 3) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s", lang_tr("Cockpit"));
    if (f == 4) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s", lang_tr("Tracking Cameras"));
    say(text);
}

/* The drone camera's frame (port choice ~Drone Camera, drone.h): on the frame's real time (a replay paused or slowed down
   is flown through), after the watched car is posed at the frame's clock; ended when another camera took the view, started
   again when the instant replay's end gave it back. */
static void drone_camera_frame(float real) {
    DroneCar car;
    if (!drone_on()) {
        g_drone = 0;
        if (drone_active()) drone_stop();
        return;
    }
    if (!drone_active()) drone_begin();
    car.id = g_follow_ai + 1;
    memcpy(car.pos, g_fpos, sizeof(car.pos));
    memcpy(car.rot, g_frot, sizeof(car.rot));
    drone_frame(real, &car);
}

void cameras_frame(void) {
    static uint64_t last_us;
    uint64_t now = thread_now_us();
    float lead, dt, real = g_cam_real_fixed;
    forced_view_frame();
    /* the session's clock of this frame, for the renderer's diagnostic labels (gfx_mark_clock) */
    gfx_mark_clock(race_clock());
    if (real <= 0) real = last_us && now > last_us ? (float)((double)(now - last_us) * 1e-6) : 0.0f;
    last_us = now;
    /* (A tick after a long time without the picture: the vehicle's cameras simply settle.) */
    if (real > 1.0f) real = 1.0f;
    follow_set(!g_driving);
    lead = follow_lead();
    dt = g_cam_pending + (lead - g_cam_lead);
    /* A lead that falls without a step behind it (a new session, a replay's pose taking over) is no time going back. */
    if (g_cam_pending >= 0 && dt < 0) dt = 0;
    dt = sim_fmaxf(-0.5f, sim_fminf(0.5f, dt));
    g_cam_pending = 0;
    g_cam_lead = lead;
    cameras_step(dt, real);
    drone_camera_frame(real);
}

/* The lead of the drawn clock at the last frame of an instant replay (rp_frame_time; set at its start). */
float g_rp_frame_lead;

/* An instant replay's time for this frame: the game moves its replay clock once a frame by the frame's time (the game
   gives the replay its clock at each frame; spec_cameras 8.4): here the frame's steps of 1/60 s plus the change of the
   drawn clock's lead, 0.5 s at most. */
float rp_frame_time(int steps) {
    float dt = (float)steps / 60.0f + (g_shown_lead - g_rp_frame_lead);
    g_rp_frame_lead = g_shown_lead;
    return sim_fmaxf(0.0f, sim_fminf(0.5f, dt));
}

/* The followed car is in the pit lane (ours by its triggers, an AI by its waypoint branch). */
static int followed_in_lane(void) {
    AiIncident inc;
    ReplayView v;
    if (rp_view(g_follow_ai, &v)) return v.in_pits;
    if (g_follow_ai < 0) return g_in_pits;
    return ai_incident(g_follow_ai, &inc) && inc.where == 2;
}

/* "Allow Swingman in Pitlane" off: our car in the lane shows the TV cockpit instead, until it leaves the lane. */
static int swingman_barred(void) {
    return g_follow_ai < 0 && g_in_pits && settings_value("Allow Swingman in Pitlane", 1) < 0.5f;
}

/* Swingman: the car's own yaw and pitch plus OrientationOffset, smoothed at OrientationRate. */
/* The swingman's orientation offset (pitch, heading) and radius: the commands' when they moved them, else the file's;
   the radius held to the car's RadiusLimits. */
static void swing_ori(const LocalCam *c, float *pitch, float *head) {
    *pitch = g_swing_set ? g_swing_ori[0] : c ? c->ori[0] : -0.2f;
    *head = g_swing_set ? g_swing_ori[1] : c ? c->ori[1] : 0;
}

float swing_radius(const LocalCam *c) {
    float r = g_swing_set ? g_swing_r : c && c->radius > 0.5f ? c->radius : 6.5f;
    if (g_swing_set && c && c->radius_limits[1] > c->radius_limits[0]) r = sim_fmaxf(c->radius_limits[0], sim_fminf(c->radius_limits[1], r));
    return r;
}

void swingman_step(float dt) {
    const LocalCam *c = local_cam("SWINGMAN");
    float op, oh, yaw, pitch;
    swing_ori(c, &op, &oh);
    yaw = cam_heading() + oh;
    pitch = sim_asinf(sim_fmaxf(-1.0f, sim_fminf(1.0f, -g_frot[7]))) + op;
    if (!g_eye_valid) {
        g_swing_yaw = yaw;
        g_swing_pitch = pitch;
        g_eye_valid = 1;
        return;
    }
    g_swing_yaw = smooth_angle(g_swing_yaw, yaw, c ? c->rate[1] : 2.25f, dt);
    g_swing_pitch = smooth_angle(g_swing_pitch, pitch, c ? c->rate[0] : 1.25f, dt);
}

/* "camlog": the frame's real time, the session clock (the replay's time while a replay plays), the lead of the drawn
   poses (0 for replayed poses), the view, the watched car's origin in the picture (pixels; "out" past its margins), its
   distance and the vertical field, then the camera's line of sight and its eye in the car's axes (x left, y up, z back):
   a camera that moves with the car keeps the car still or moving smoothly in the picture, and an attached camera keeps
   both steady. */
void camlog_frame(float w, float h) {
    float sx = 0, sy = 0, d[3], f[3], e[3], len;
    char line[400];
    int k, in, replayed = rp_on();
    for (k = 0; k < 3; k++) {
        d[k] = g_fpos[k] - g_dp.eye[k];
        f[k] = g_dp.target[k] - g_dp.eye[k];
        e[k] = g_dp.eye[k] - g_fpos[k];
    }
    len = sqrtf(v3_dot(f, f));
    if (len > 1e-6f)
        for (k = 0; k < 3; k++) f[k] /= len;
    in = label_project(g_fpos, w, h, &sx, &sy);
    snprintf(line, sizeof(line),
             "camlog: us %llu clock %.5f lead %.5f view %s car %d at %.3f %.3f px%s dist %.3f fov %.4f sight %.6f %.6f %.6f eye %.4f %.4f %.4f",
             (unsigned long long)thread_now_us(), replayed ? replay_time() : (double)g_clock, replayed ? 0.0 : (double)g_shown_lead,
             race_camera_name(), g_follow_ai, sx, sy, in ? "" : " out",
             sqrtf(v3_dot(d, d)), g_dp.lens[0], g_frot[0] * f[0] + g_frot[1] * f[1] + g_frot[2] * f[2],
             g_frot[3] * f[0] + g_frot[4] * f[1] + g_frot[5] * f[2], g_frot[6] * f[0] + g_frot[7] * f[1] + g_frot[8] * f[2],
             g_frot[0] * e[0] + g_frot[1] * e[1] + g_frot[2] * e[2], g_frot[3] * e[0] + g_frot[4] * e[1] + g_frot[5] * e[2],
             g_frot[6] * e[0] + g_frot[7] * e[1] + g_frot[8] * e[2]);
    {
        /* The car's heading as drawn and as its last tick left it (an AI's, or the player's under the AI; rad, about
           the vertical), its yaw rate carried to the drawing (rad/s) and the time since that tick: a heading that jumps
           in the ticks is the simulation's, one that jumps only as drawn is the carry's or the frame's clock's (PORTING
           "Body yaw jerks under Vita3K"). */
        float tr[9], tw[3], since = 0;
        size_t n = strlen(line);
        if (!replayed && ai_tick_state(g_follow_ai, tr, tw, &since))
            snprintf(line + n, sizeof(line) - n, " yaw %.6f tick %.6f w %.5f since %.5f", sim_atan2f(g_frot[6], g_frot[8]), sim_atan2f(tr[6], tr[8]),
                     tw[1], since);
    }
    glview_log(line);
}

float g_test_look[2]; /* test word "look=P,H" (main.c): the view raised by P degrees and turned by H */
int g_test_look_on;

void race_test_look(float pitch, float heading) {
    g_test_look[0] = pitch * 0.017453293f;
    g_test_look[1] = heading * 0.017453293f;
    g_test_look_on = 1;
}

float g_test_view[6]; /* test word "viewat=EX,EY,EZ,TX,TY,TZ" (main.c): the eye and the target in the watched car's space */
int g_test_view_on;
void race_test_car_solo(int on) {
    g_test_car_solo = on;
    track_test_car_solo(on);
}

void race_test_view_world(const float v[6]) {
    memcpy(g_test_view, v, sizeof(g_test_view));
    g_test_view_on = 2;
}

float g_test_view_near;
void race_test_view_near(float m) {
    g_test_view_near = m;
}

void race_test_view(const float v[6]) {
    memcpy(g_test_view, v, sizeof(g_test_view));
    g_test_view_on = 1;
}

/* Test word "campath=FILE" (port tool, the trailer's moving cameras): keys, one a line, "T MODE EX EY EZ TX TY TZ [FOV
   [EASE]]" ('#' a comment): at the session's clock T s, the eye and the target in the world (MODE w) or in the watched
   car's space (MODE c), the vertical field of view in degrees (0: the camera's own). Between two keys the view follows a
   Catmull-Rom curve through the keys, each key placed for the frame (a car's key moves with the car); EASE 1 eases the
   segment that starts at that key in and out. Held before the first key and after the last. */
#define CAMPATH_MAX 64
typedef struct CamKey {
    float t, v[6], fov;
    int car, ease;
} CamKey;
static CamKey g_campath[CAMPATH_MAX];
int g_campath_n;

int race_test_campath(const char *path) {
    FILE *f = fopen(path, "rb");
    char line[256];
    g_campath_n = 0;
    if (!f) return 0;
    while (g_campath_n < CAMPATH_MAX && fgets(line, sizeof(line), f)) {
        CamKey *k = &g_campath[g_campath_n];
        char mode[8];
        float fov = 0;
        int ease = 0, got;
        if (line[0] == '#') continue;
        got = sscanf(line, "%f %7s %f %f %f %f %f %f %f %d", &k->t, mode, &k->v[0], &k->v[1], &k->v[2], &k->v[3], &k->v[4],
                     &k->v[5], &fov, &ease);
        if (got < 8) continue;
        k->car = mode[0] == 'c' || mode[0] == 'C';
        k->fov = got >= 9 ? fov : 0;
        k->ease = got >= 10 ? ease : 0;
        g_campath_n++;
    }
    fclose(f);
    return g_campath_n;
}

static void campath_place(const CamKey *k, float out[6]) {
    int a;
    for (a = 0; a < 3; a++) {
        if (k->car) {
            out[a] = g_fpos[a] + g_frot[a] * k->v[0] + g_frot[3 + a] * k->v[1] + g_frot[6 + a] * k->v[2];
            out[3 + a] = g_fpos[a] + g_frot[a] * k->v[3] + g_frot[3 + a] * k->v[4] + g_frot[6 + a] * k->v[5];
        } else {
            out[a] = k->v[a];
            out[3 + a] = k->v[3 + a];
        }
    }
}

/* The path's eye and target at the clock t, the session's double (the frame's drawn clock, not its float, which would
   move the path by the float's steps late in a session); returns the field of view (0: the camera's). */
float campath_view(double t, float eye[3], float target[3]) {
    const CamKey *k = g_campath;
    int n = g_campath_n, i = 0, a, idx[4];
    float p[4][6], s, s2, s3, d;
    if (n == 1 || t <= k[0].t || t >= k[n - 1].t) {
        const CamKey *e = n == 1 || t <= k[0].t ? &k[0] : &k[n - 1];
        campath_place(e, p[0]);
        memcpy(eye, p[0], 3 * sizeof(float));
        memcpy(target, p[0] + 3, 3 * sizeof(float));
        return e->fov;
    }
    while (i + 2 < n && t >= k[i + 1].t) i++;
    d = k[i + 1].t - k[i].t;
    s = d > 1e-6f ? (t - k[i].t) / d : 1.0f;
    if (k[i].ease) s = s * s * (3.0f - 2.0f * s);
    /* A key with EASE 1 starts a shot: the curve never reaches over it into the shot before or after (each shot's keys
       alone shape it). Nor does it take as a neighbour a key of the other space than the segment's end beside it: a
       world key against a car's key placed for the frame stands as far from it as the car went (hundreds of metres a
       few seconds after the start), and its share of the curve (-s (1 - s)^2 / 2) carried the camera that far ahead of
       the car it was keyed to (the trailer's first takes: the camera ran ahead of its car as it accelerated, into the
       grass of the first chicane, then came back by the segment's end). */
    idx[0] = i > 0 && !k[i].ease && k[i - 1].car == k[i].car ? i - 1 : i;
    idx[1] = i;
    idx[2] = i + 1;
    idx[3] = i + 2 < n && !k[i + 2].ease && k[i + 2].car == k[i + 1].car ? i + 2 : i + 1;
    for (a = 0; a < 4; a++) campath_place(&k[idx[a]], p[a]);
    s2 = s * s;
    s3 = s2 * s;
    for (a = 0; a < 6; a++) {
        float v = 0.5f * (2.0f * p[1][a] + (p[2][a] - p[0][a]) * s + (2.0f * p[0][a] - 5.0f * p[1][a] + 4.0f * p[2][a] - p[3][a]) * s2 +
                          (3.0f * p[1][a] - p[0][a] - 3.0f * p[2][a] + p[3][a]) * s3);
        if (a < 3) eye[a] = v;
        else target[a - 3] = v;
    }
    if (k[i].fov > 0 && k[i + 1].fov > 0) return k[i].fov + (k[i + 1].fov - k[i].fov) * s;
    return k[i].fov > 0 ? k[i].fov : k[i + 1].fov;
}

/* Port tool: the main view's camera and its clip planes (before Auto Detail Framerate's f) said in the log whenever they
   change, the "view planes" lines of the far planes' survey (spec_reglages 4.3). */
void view_planes_said(void) {
    static char said[40];
    static float said_near = -1.0f, said_far = -1.0f;
    const char *name = race_camera_name();
    char line[200];
    if (g_cam_thumbs || (strcmp(said, name) == 0 && said_near == g_dp.lens[1] && said_far == g_dp.range[0])) return;
    str_copy(said, sizeof(said), name);
    said_near = g_dp.lens[1];
    said_far = g_dp.range[0];
    snprintf(line, sizeof(line), "view planes: %s near %.3f far %.1f (the scene's MAINVIEW far %.1f)", name, (double)said_near, (double)said_far,
             (double)track_main_view_far());
    glview_log(line);
}

const char *race_camera_name(void) {
    if (drone_on()) return "Drone";
    if (g_spectator && g_camera == CAM_TRACKSIDE) return g_tcam_cur >= 0 ? g_tcam[g_tcam_cur].name : "Spectator";
    switch (g_camera) {
    case CAM_COCKPIT: return "Cockpit";
    case CAM_NOSE: return "Nose";
    case CAM_TV_COCKPIT: return "TV Cockpit";
    case CAM_ONBOARD: return onboard_cam(g_onboard) ? onboard_cam(g_onboard)->name : "Onboard";
    case CAM_TRACKSIDE: return g_tcam_cur >= 0 ? g_tcam[g_tcam_cur].name : "Trackside";
    default: return "Swingman";
    }
}

/* Port tool, the "perf:" line: the camera of the frame just drawn, the cockpit with its rear view apart. */
int race_view_kind(void) {
    int cam = view_cam();
    if (cam == CAM_COCKPIT) return g_dp.mirror ? 0 : 1;
    return cam >= CAM_NOSE && cam <= CAM_TRACKSIDE ? cam + 1 : 1;
}

const char *race_view_kind_name(int kind) {
    static const char *const names[RACE_VIEW_KINDS] = {"cockpit+mirror", "cockpit", "nose", "tvcockpit", "onboard", "swingman",
                                                         "trackside"};
    return kind >= 0 && kind < RACE_VIEW_KINDS ? names[kind] : "?";
}

int race_camera_inside(void) {
    int cam = view_cam();
    return (g_driving || g_monitor_seen) && (cam == CAM_COCKPIT || cam == CAM_NOSE || cam == CAM_TV_COCKPIT || cam == CAM_ONBOARD);
}

int race_monitor_visible(void) {
    return g_active && !g_driving && g_monitor_seen;
}

int race_camera_group(void) {
    if (g_camera == CAM_TRACKSIDE) return g_spectator ? RACE_CAMS_SPECTATOR : RACE_CAMS_TRACKING;
    if (g_camera == CAM_ONBOARD) return RACE_CAMS_ONBOARD;
    if (g_camera == CAM_SWINGMAN) return RACE_CAMS_SWINGMAN;
    return RACE_CAMS_DRIVING;
}

int race_camera_group_ok(int group) {
    if (!g_active) return 0;
    if (group == RACE_CAMS_ONBOARD) return onboard_count() > 0;
    if (group == RACE_CAMS_SPECTATOR) return port_on(PORT_DRONE_CAMERA) || g_tcam_tracking > 0;
    if (group == RACE_CAMS_TRACKING) return g_tcam_count > 0;
    return group >= 0 && group < RACE_CAM_GROUPS;
}

void race_camera_press(int group) {
    if (!g_active) return;
    switch (group) {
    case RACE_CAMS_DRIVING: press_driving(); break;
    case RACE_CAMS_ONBOARD: press_onboard(); break;
    case RACE_CAMS_SWINGMAN: press_swingman(); break;
    case RACE_CAMS_SPECTATOR: press_spectator(); break;
    case RACE_CAMS_TRACKING: press_tracking(); break;
    default: break;
    }
}

/* Monitor, Triangle: the next group's command (driving, onboard, swingman, spectator, tracking), skipping the
   groups this car or track has no camera for. */
void race_monitor_camera(void) {
    int g = race_camera_group(), k;
    for (k = 1; k <= RACE_CAM_GROUPS; k++) {
        int n = (g + k) % RACE_CAM_GROUPS;
        if (race_camera_group_ok(n)) {
            race_camera_press(n);
            return;
        }
    }
}

/* ---------- The cameras' manager's commands of each frame (spec_commandes 10) ---------- */

/* View Next / Previous / Original Vehicle (spec_commandes 10.2): the car whose place is the watched one's - 1 (Next:
   the one ahead) or + 1 (Previous: behind), round past the first and the last, a car not in the field skipped; nothing
   when no other is found; Original: one's own. Each leaves the spectator mode and the free view first; the onboard
   index is kept within the new car's list (follow_set). watch: the car the cameras follow (g_drive_watch in the car,
   the monitor's g_watch there). */
void view_vehicle(int dir, int *watch) {
    int cap = race_field_n(), n, i, me = -1;
    RaceStanding st[cap > 0 ? cap : 1];
    /* The drone camera stays: it may come back behind the new car (port choice ~Drone Camera). */
    if (!drone_on()) leave_spectator();
    if (dir == 0) {
        *watch = -1;
        return;
    }
    n = race_standings(st, cap);
    for (i = 0; i < n; i++) {
        if (st[i].ai == (g_follow_ai >= 0 ? g_follow_ai : -1)) me = i;
    }
    if (me < 0 || n < 2) return;
    for (i = 1; i < n; i++) {
        int k = ((me + dir * i) % n + n) % n;
        if (st[k].ai < 0 || ai_present(st[k].ai)) {
            *watch = st[k].ai;
            return;
        }
    }
}

/* Push To change camera view (spec_cameras 1.9): once a press (its own latch). Out of the swingman: from the TV cockpit
   (k = 2) to the swingman with k back to 0, else as Driving Cameras; in the swingman: as Driving Cameras, k then 0.
   Cycle: nosecam, cockpit, TV cockpit, swingman. */
void camera_change(void) {
    if (view_cam() != CAM_SWINGMAN) {
        if (g_drive_k == 2) {
            leave_spectator();
            set_vehicle_view(CAM_SWINGMAN);
            g_drive_k = 0;
            return;
        }
        press_driving();
        return;
    }
    press_driving();
    g_drive_k = 0;
}

/* The swingman's adjustments (spec_cameras 1.6, 4.4), on the frame's real time while held, in the swingman only: Up /
   Down the pitch offset -0.5 / +0.5 rad/s within PitchLimits ([-b, -a] degrees; [-2.95, -0.01] rad without the key),
   Left / Right the heading +2 / -2 rad/s, Zoom In / Out the radius -6 / +6 m/s within RadiusLimits; the smoothed angles
   move by as much (no lag); Reset: the offset (-0.2, 0), the radius kept. */
void swingman_adjust(const unsigned char *on, float dt) {
    const LocalCam *c = local_cam("SWINGMAN");
    float lo = -2.95f, hi = -0.01f, dp = 0, dh = 0;
    if (!g_swing_set) {
        swing_ori(c, &g_swing_ori[0], &g_swing_ori[1]);
        g_swing_r = swing_radius(c);
        g_swing_set = 1;
    }
    if (c && c->have_pitch_limits) {
        hi = sim_fmaxf(-1.5707964f, sim_fminf(1.5707964f, -c->pitch_limits[0] * 3.14159265f / 180.0f));
        lo = sim_fminf(hi, sim_fmaxf(-3.11f, -c->pitch_limits[1] * 3.14159265f / 180.0f));
    }
    if (on[CTL_SWINGMAN_UP]) dp -= 0.5f * dt;
    if (on[CTL_SWINGMAN_DOWN]) dp += 0.5f * dt;
    if (on[CTL_SWINGMAN_LEFT]) dh += 2.0f * dt;
    if (on[CTL_SWINGMAN_RIGHT]) dh -= 2.0f * dt;
    if (dp != 0) {
        float was = g_swing_ori[0];
        g_swing_ori[0] = sim_fmaxf(lo, sim_fminf(hi, was + dp));
        g_swing_pitch += g_swing_ori[0] - was;
    }
    if (dh != 0) {
        g_swing_ori[1] = wrap_pi(g_swing_ori[1] + dh);
        g_swing_yaw = wrap_pi(g_swing_yaw + dh);
    }
    if (on[CTL_SWINGMAN_ZOOM_IN]) g_swing_r -= 6.0f * dt;
    if (on[CTL_SWINGMAN_ZOOM_OUT]) g_swing_r += 6.0f * dt;
    if (c && c->radius_limits[1] > c->radius_limits[0]) g_swing_r = sim_fmaxf(c->radius_limits[0], sim_fminf(c->radius_limits[1], g_swing_r));
    if (on[CTL_SWINGMAN_RESET]) {
        g_swing_ori[0] = -0.2f;
        g_swing_ori[1] = 0;
    }
}

/* The free view at every frame (spec_commandes 10.4): the mouse turns it (heading + dx x Freelook Mouse Yaw Speed x k,
   pitch - dy x Freelook Mouse Pitch Speed x k, k = the camera's vertical field / 1.309 rad); Cam Turn Left / Right,
   Tilt Up / Down and Tilt Left / Right accelerate heading, pitch and bank (Freelook Keyboard Yaw / Pitch Accel, 4
   rad/s2 for the bank) up to their speeds (Freelook Keyboard Yaw / Pitch Speed, 1.5 rad/s), slowing at their Decel (4
   for the bank) without them; heading round 2 pi, pitch within +-pi/2. Cam Move Forward / Backward / Right / Left /
   Down / Up move the view along its axes at Freemove Forward / Right / Down Speed x (1 - 0.9 Cam Move Slowly), on twice
   the frame's time for a car's camera (five times for a track's); Cam Zoom In / Out scale its field by 1 -+ 0.9 x their
   value x that time, the horizontal field kept under 170 degrees and the vertical over 3. */
void free_view_frame(const RaceInput *in, float dt) {
    const float *v = in->cmd_value;
    float k = 1.0f, a[3] = {0, 0, 0}, dm = dt * (g_camera == CAM_TRACKSIDE ? 5.0f : 2.0f), slow = 1.0f - v[CTL_CAM_SLOW_MOVE] * 0.9f;
    float lim[3], dec[3], acc[2];
    int i;
    if (g_dp.lens[0] > 0) k = g_dp.lens[0] * 3.14159265f / 180.0f / 1.309f;
    if (in->mouse_dx) g_free_ang[1] += (float)in->mouse_dx * settings_value("Freelook Mouse Yaw Speed", 0.004f) * k;
    if (in->mouse_dy) g_free_ang[0] -= (float)in->mouse_dy * settings_value("Freelook Mouse Pitch Speed", 0.004f) * k;
    acc[0] = settings_value("Freelook Keyboard Pitch Accel", 4.0f);
    acc[1] = settings_value("Freelook Keyboard Yaw Accel", 4.0f);
    lim[0] = settings_value("Freelook Keyboard Pitch Speed", 1.5f);
    lim[1] = settings_value("Freelook Keyboard Yaw Speed", 1.5f);
    lim[2] = 1.5f;
    dec[0] = settings_value("Freelook Keyboard Pitch Decel", 4.0f);
    dec[1] = settings_value("Freelook Keyboard Yaw Decel", 4.0f);
    dec[2] = 4.0f;
    if (v[CTL_CAM_TILT_UP] != 0) a[0] = acc[0] * dt;
    if (v[CTL_CAM_TILT_DOWN] != 0) a[0] -= acc[0] * dt;
    if (v[CTL_CAM_TURN_LEFT] != 0) a[1] = -acc[1] * dt;
    if (v[CTL_CAM_TURN_RIGHT] != 0) a[1] += acc[1] * dt;
    if (v[CTL_CAM_TILT_LEFT] != 0) a[2] = -4.0f * dt;
    if (v[CTL_CAM_TILT_RIGHT] != 0) a[2] += 4.0f * dt;
    for (i = 0; i < 3; i++) {
        if (a[i] != 0) {
            g_free_spd[i] = sim_fmaxf(-lim[i], sim_fminf(lim[i], g_free_spd[i] + a[i]));
        } else if (g_free_spd[i] > 0) {
            g_free_spd[i] = sim_fmaxf(0.0f, g_free_spd[i] - dt * dec[i]);
        } else if (g_free_spd[i] < 0) {
            g_free_spd[i] = sim_fminf(0.0f, g_free_spd[i] + dt * dec[i]);
        }
        g_free_ang[i] += dt * g_free_spd[i];
    }
    if (g_free_ang[1] > 6.2831855f) g_free_ang[1] -= 6.2831855f;
    else if (g_free_ang[1] < 0) g_free_ang[1] += 6.2831855f;
    g_free_ang[0] = sim_fmaxf(-1.5707964f, sim_fminf(1.5707964f, g_free_ang[0]));
    {
        /* The moves along the view as it is turned now, kept in the camera's own axes. */
        float f = settings_value("Freemove Forward Speed", 2.0f) * dm * slow, r = settings_value("Freemove Right Speed", 2.0f) * dm * slow;
        float dn = settings_value("Freemove Down Speed", 2.0f) * dm * slow;
        float m[3] = {(v[CTL_CAM_MOVE_RIGHT] - v[CTL_CAM_MOVE_LEFT]) * r, (v[CTL_CAM_MOVE_UP] - v[CTL_CAM_MOVE_DOWN]) * dn,
                      (v[CTL_CAM_MOVE_FORWARD] - v[CTL_CAM_MOVE_BACKWARD]) * f};
        float ch = sim_cosf(g_free_ang[1]), sh = sim_sinf(g_free_ang[1]), cp = sim_cosf(g_free_ang[0]), sp = sim_sinf(g_free_ang[0]);
        /* Pitch about the right axis, then heading about the up axis (heading toward the right). */
        float y1 = m[1] * cp + m[2] * sp, z1 = m[2] * cp - m[1] * sp;
        g_free_off[0] += m[0] * ch + z1 * sh;
        g_free_off[1] += y1;
        g_free_off[2] += z1 * ch - m[0] * sh;
    }
    {
        float z = v[CTL_CAM_ZOOM_IN] * 0.9f - v[CTL_CAM_ZOOM_OUT] * 0.9f;
        if (z != 0) {
            float nz = g_free_zoom * (1.0f - z * dm), fy = g_dp.lens[0] > 0 ? g_dp.lens[0] : 45.0f;
            float fx = 2.0f * sim_atan2f(sim_tanf(fy * 3.14159265f / 360.0f) * 4.0f / 3.0f, 1.0f) * 180.0f / 3.14159265f;
            if (fx / g_free_zoom * nz <= 170.0f && fy / g_free_zoom * nz > 3.0f) g_free_zoom = nz;
        }
    }
}
