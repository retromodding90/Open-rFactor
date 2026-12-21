/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* No program's own mode (addon.h): rfpc.exe's, Car Tool's, the dedicated server's and the Vita's piece
   (cmake/sources.cmake RFV_SOURCES_ADDON_PUBLIC). Every hook does nothing: the game runs as the public sources build
   it. */
#include "addon.h"

int addon_start(const AddonHost *host) {
    (void)host;
    return 0;
}

int addon_on(void) {
    return 0;
}

int addon_turn(void) {
    return 0;
}

int addon_request(void) {
    return 0;
}

void addon_track_loaded(int ok) {
    (void)ok;
}

int addon_escape(void) {
    return 0;
}

int addon_screen(void) {
    return 0;
}

void addon_screen_draw(void) {
}

void addon_drive(struct ControlState *cs) {
    (void)cs;
}

int addon_hud_hidden(void) {
    return 0;
}

int addon_hud_part_off(int part) {
    (void)part;
    return 0;
}

void addon_draw_2d(void) {
}

int addon_camera(float eye[3], float target[3], float up[3], float *fov) {
    (void)eye;
    (void)target;
    (void)up;
    (void)fov;
    return 0;
}

void addon_draw_scene(const struct CrewDrawCtx *ctx) {
    (void)ctx;
}
