/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The game's cinematic scripts and its walk along the grid (spec_mods_seuls 1 to 4 and 6): the track's
 * <GDB without extension>.cin, a tree of events whose CinematicEvent actions move the cameras, the watched car and the
 * walk of a TrackingCam along the grid; the steward plays its PreRacePresentation in the race's phase 2 (race.c).
 *
 * The module is the script's logic alone: the cameras, the cars and the TV channel are the host's (race.c), reached by
 * the callbacks below. A camera is a handle the host gives (> 0), 0 none. A car is the host's watched-car id.
 */
#pragma once

#include <stddef.h>

typedef struct CinemaHost {
    /* A camera by name (the watched car's LocalCams, then the track's cameras), 0 none. */
    int (*cam_find)(const char *name);
    /* <player>: the watched car's camera of the Starting View. */
    int (*cam_player)(void);
    /* The view's current camera (the walk's own while it runs, CINEMA_WALK_CAM). */
    int (*cam_current)(void);
    void (*cam_select)(int handle);
    /* The script holds the cameras: the track cameras' automatic choice stops while on. */
    void (*cam_hold)(int on);
    /* The view goes to the track's cameras without a press (the game's mode 10). */
    void (*cam_trackside)(void);
    /* The cars of the session, their places (1 = first) and ids; the player's car; the watched car. */
    int (*cars)(void);
    int (*car_place)(int i);
    int (*car_id)(int i);
    int (*car_player)(void);
    int (*watched)(void);
    void (*watch)(int id);
    /* A grid slot's position (the game's slots, those past the AIW's carried on). */
    int (*grid_slot)(int slot, float pos[3]);
    /* The TV channel: a module posted (at_once: no 0.5 s wait), the channel emptied, the module on show moved on. */
    void (*tv_post)(int id, int at_once);
    void (*tv_clear)(void);
    void (*tv_next)(void);
    /* The game's rand() (gamerand.h). */
    int (*rand)(void);
    void (*note)(const char *line);
} CinemaHost;

/* A track camera's angles (its file's Orientation, the walk's look): pitch = asin(d.y), heading = pi - atan2(-d.x,
   -d.z) (checked against the AIW: the StaticCams of Barcelona_GP look at the track this way); track_cam_dir gives the
   unit direction d of (pitch, heading), track_cam_angles the angles of d (heading 0 when d is vertical). */
void track_cam_dir(float pitch, float head, float d[3]);
void track_cam_angles(const float d[3], float *pitch, float *head);

/* The walk's camera handle (cam_current while the walk shows it). */
#define CINEMA_WALK_CAM 0x7FFF0001

void cinema_host(const CinemaHost *host);
/* The start of a race: the script stopped, the track's .cin read (the GDB path, its extension replaced), the event
   chosen; 1 when it is ready to start (state 2). */
int cinema_prepare(const char *gdb_path, const char *event);
/* The script's state: -1 none, 1 no event, 2 ready, 4 playing, 5 ended by SCRIPT_END. */
int cinema_state(void);
/* Playing: an action is under way (state 4; the game's 3 never occurs). */
int cinema_playing(void);
/* The script's own clock (s since its start). */
float cinema_clock(void);
/* State 2 or 3: started (the original and last cameras, the watched car kept). */
void cinema_start(void);
/* A frame of a playing script. */
void cinema_step(float dt);
/* The walk ended if one runs, then the script stopped: the last camera chosen again, the watched car given back, the
   hold let go. */
void cinema_stop(void);
/* The walk's view while its camera shows: eye, pitch and heading, vertical FOV (degrees), clip planes, LOD multiplier.
   0 when the walk does not show. */
int cinema_walk_view(float eye[3], float look[2], float *vfov, float clip[2], float *lod);
/* The nationality of the game's table a driver's text gives (compared with its case), the first one, "Albanian", when
   the table lacks it: the grid sign's flag is that name in capitals + .BMP. */
const char *cinema_nationality(const char *text);
