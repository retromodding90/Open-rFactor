/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuzz target of the cockpit information (a car's cockpit INI: the eye point, the mirror, the digital readouts,
   the gauges' keys), cockpit.c and its cockpit_*.c themselves built into tools/filefuzz (build.py's stubs answer the
   drawing). */
#include "../../game/cockpit.c"
#include "../../game/cockpit_displays.c"
#include "../../game/cockpit_raster.c"
#include "../../game/cockpit_full.c"

int ff_cockpit(const char *text) {
    cockpit_reset();
    cockpit_parse(text);
    cockpit_reset();
    return 1;
}
