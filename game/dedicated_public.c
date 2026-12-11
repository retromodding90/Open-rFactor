/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The dedicated server absent (dedicated.h): rfpc.exe's, Car Tool's and the Vita's piece (cmake/sources.cmake
   RFV_SOURCES_DEDICATED_PUBLIC). The dedicated server is dedicated.exe, a closed program of Open-rFactor's releases
   built of the engine and its own files (RFV_SOURCES_DEDICATED); here the game's word +dedicated is only answered:
   a line of the log and a box say where the dedicated server is, and the program ends. */
#include "dedicated.h"

#include "cmdline.h"
#include "plat.h"

#include <string.h>

/* A word of the command line standing alone (as main.c reads the game's words). */

int ded_program(void) {
    return 0;
}

int ded_start(const DedHost *host) {
    if (!cmdline_has_word("+dedicated")) return 0;
    if (host && host->log)
        host->log("dedicated: +dedicated: the dedicated server is not this program: it is dedicated.exe, beside rfpc.exe in Open-rFactor's "
                  "releases (the launcher's Dedicated server page starts it); the program ends");
    plat_message_box("Open-rFactor", "The dedicated server is the program dedicated.exe, beside rfpc.exe in Open-rFactor's releases: the "
                                     "launcher's Dedicated server page starts it.\n\nrfpc.exe runs the game only; it ends now.");
    return -1;
}

int ded_on(void) {
    return 0;
}

int ded_turn(void) {
    return 0;
}

int ded_request(void) {
    return 0;
}

int ded_track_loaded(int ok) {
    (void)ok;
    return 0;
}

int ded_command(int peer, const char *text) {
    (void)peer;
    (void)text;
    return 0;
}

void ded_net_frame(double now) {
    (void)now;
}
