/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A closed program built on the engine with a mode of its own (a program of Open-rFactor's releases beside rfpc.exe, as
   dedicated.exe and cartool.exe are: the engine's objects and its own files). rfpc.exe, Car Tool, the dedicated server
   and the Vita link addon_public.c instead: no such mode, every hook below does nothing and the game is exactly what
   the public sources build. The engine calls these hooks from its frame, never from the simulation's steps: a mode
   reads the session through the engine's own interfaces (race.h, track.h, spin.h...) and changes nothing of the
   simulation's rules (none of the network identity's files calls them). */
#pragma once

#include <stddef.h>

struct ControlState;
struct CrewDrawCtx;

/* What main.c gives the program at its start. */
typedef struct AddonHost {
    void (*log)(const char *line);  /* a line of the log (log.txt) */
    void (*leave_session)(void);    /* the session left (the track unloaded) */
} AddonHost;

/* ---- main.c ---- */

/* The program's start, right after the platform's: 1 its mode runs (no intro, its own session and frame), 0 the
   game. */
int addon_start(const AddonHost *host);
/* 1 while the program's mode runs. */
int addon_on(void);
/* Each turn of the main loop, first (no step runs): its own work between frames (its network, a car changed); 1 the
   program ends now (its exit code set: plat_set_exit_code). */
int addon_turn(void);
/* The load it asks of the menus' frame (apps.h APPS_REQ_*), 0 none: its session set up as a test sets one up. */
int addon_request(void);
/* The track's load it asked is over (ok: 1 loaded, 0 failed). */
void addon_track_loaded(int ok);
/* Escape pressed in the car: 1 when the mode took it (the game's box of Escape not opened). */
int addon_escape(void);
/* 1 while the mode shows its own screen in the menus' place (out of the car: its start, its load): the menus then read
   nothing and addon_screen_draw draws the whole frame (begun, drawn and swapped). */
int addon_screen(void);
void addon_screen_draw(void);

/* ---- main_drive.c ---- */

/* The driving frame's commands as read (controls.h), before the frame's steps: the mode may take them (the player on
   foot drives no car) and runs its own frame there, on the main thread, while no step runs. */
void addon_drive(struct ControlState *cs);
/* 1 while the game's HUD is not drawn (the player out of his car). */
int addon_hud_hidden(void);
/* Its 2D, over the frame's picture and the HUD, before the swap. */
void addon_draw_2d(void);

/* ---- hudwidgets.c ---- */

/* 1 when the mode leaves a part of the game's HUD out (hudwidgets.h HudWidgetPart): one whose figures its session
   does not give (the place and the laps of a session it does not run, the line of its lap). */
int addon_hud_part_off(int part);

/* ---- drone.c ---- */

/* The camera the mode gives in place of the drone's own flight (drone.h): its eye, a point it looks at, its up and its
   vertical field of view (degrees); 1 given (the drone then reads no input and draws no help), 0 none. */
int addon_camera(float eye[3], float target[3], float up[3], float *fov);

/* ---- crew.c ---- */

/* Its own people and things in a 3D view's opaque pass and the sun's cascades, as crew.c draws the pit crews (crew.h
   CrewDrawCtx: the view's matrices, its eye, its visibility tests; mirror: the rear view). */
void addon_draw_scene(const struct CrewDrawCtx *ctx);
