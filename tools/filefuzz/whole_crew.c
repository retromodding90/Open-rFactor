/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuzz target of a crew set's crew.ini (a pit crew dropped into the Mods folder: docs/MODS.md, "Pit crews"):
   crew_load.c's reader, both its passes, and crew_mods.c's [Set] Complete= and the men it leaves out, its
   RepairPlace= lines on the men and the new wheels, and its [Set] Version= as a network session names a pack
   (pack_version), built into tools/filefuzz (build.py's stubs answer the drawing
   and the rest of the crew); its models are glTF, read by cgltf. */
#include "../../game/crew_load.c"
#include "../../game/crew_mods.c"
#include "../../game/third_party/cgltf.c"

/* The input as a set of Mods/PitCrew/GT (read_file serves it whatever the path: stubs.c). */
int ff_crew(void) {
    char model[96] = "", version[CREW_PACK_VERSION_MAX + 1];
    g_cur = &g_crew_sets[0];
    memset(g_cur, 0, sizeof(*g_cur));
    g_set.kind = -1;
    g_set.mod = 1;
    if (read_ini("crew.ini", 0, model, sizeof(model))) {
        read_ini("crew.ini", 1, model, sizeof(model));
        crew_complete_roles();
        crew_repair_places();
    }
    free_set();
    pack_version("Mods/PitCrew/GT", version, sizeof(version));
    for (size_t i = 0; version[i]; i++) {
        /* (a version is printable and bounded: it travels in the server's information, NetServerInfo.crew) */
        if (i >= CREW_PACK_VERSION_MAX || version[i] < 0x20 || version[i] >= 0x7f) abort();
    }
    return 1;
}
