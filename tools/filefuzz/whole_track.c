/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuzz targets of the scene file (SCN) and of the AI's waypoints (AIW) as the track reads them: track.c and its
   track_*.c themselves, built into tools/filefuzz with everything they reach beyond the readers answered by stubs
   (tools/filefuzz/build.py makes them from the headers: nothing drawn, no file found but the input). The readers are
   the shipped ones, their static functions reached by including the files. */
#include "../../game/track.c"
#include "../../game/track_aiw.c"
#include "../../game/track_build.c"
#include "../../game/track_draw.c"
#include "../../game/track_gdb.c"
#include "../../game/track_ground.c"
#include "../../game/track_groups.c"
#include "../../game/track_pits.c"
#include "../../game/track_scn.c"
#include "../../game/track_sky.c"
#include "../../game/track_sun.c"
#include "../../game/track_survey.c"
#include "../../game/track_textures.c"
#include "../../game/track_tod.c"
#include "../../game/track_water.c"
#include "../../game/track_wet.c"

/* A scene file's text as track_load reads it (parse_scn: the instances, the views, the lights, the groups, IncludeFile
   through the stubbed reader). */
int ff_scn(const char *text) {
    int count = 0;
    /* (the requests in track.c's own growing table, as track_load gives it) */
    parse_scn(text, "GameData/Locations/Fuzz", &g_reqs, &count);
    scg_names_free();
    return count >= 0;
}

/* The AIW's waypoints, the grid, the pits and the teleports (parse_aiw), then the line count the AI reads them with. */
int ff_aiw(const char *text) {
    parse_aiw(text);
    return track_line_count() >= 0;
}
