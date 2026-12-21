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
#include "../../game/track_drive.c"
#include "../../game/track_gdb.c"
#include "../../game/track_ground.c"
#include "../../game/track_groups.c"
#include "../../game/track_hgt.c"
#include "../../game/track_pits.c"
#include "../../game/track_scn.c"
#include "../../game/track_sky.c"
#include "../../game/track_stream.c"
#include "../../game/track_sun.c"
#include "../../game/track_survey.c"
#include "../../game/track_textures.c"
#include "../../game/track_tod.c"
#include "../../game/track_water.c"
#include "../../game/track_wet.c"

/* A scene file's text as track_load reads it (parse_scn: the instances, the views, the lights, the groups, IncludeFile
   through the stubbed reader; the regions loaded while driving noted, then let go). */
int ff_scn(const char *text) {
    int count = 0;
    /* (the requests in track.c's own growing table, as track_load gives it; the regions chosen by the path of the AIW
       beside the GDB, which the stubbed reader answers with the input itself) */
    stream_begin("GameData/Locations/Fuzz/fuzz.gdb");
    parse_scn(text, "GameData/Locations/Fuzz", &g_reqs, &count);
    stream_end();
    scg_names_free();
    drive_regions_free();
    return count >= 0;
}

/* A height grid (track_hgt.c): its header read, then its primitives made, with their uv sets, colours and skirts (the
   material's GMT, read by name, is not there); then the same grid as a region loaded while driving builds it
   (hgt_mesh_plain: positions only, plain allocations). */
int ff_hgt(const uint8_t *data, size_t size) {
    Hgt g;
    GmtMesh mesh;
    int ok;
    memset(&mesh, 0, sizeof(mesh));
    if (!hgt_head(data, size, &g)) return 0;
    ok = hgt_geometry(&g, &mesh, 1, 1, gmt_array_alloc);
    gmt_free(&mesh);
    if (hgt_mesh_plain(data, size, &mesh)) hgt_mesh_plain_free(&mesh);
    return ok;
}

/* The AIW's waypoints, the grid, the pits and the teleports (parse_aiw), then the line count the AI reads them with. */
int ff_aiw(const char *text) {
    parse_aiw(text);
    return track_line_count() >= 0;
}
