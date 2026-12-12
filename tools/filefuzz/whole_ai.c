/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuzz target of the AI's own reading of the AIW (aiw_lines: each waypoint's width and score, the header's keys the
   AI reads itself), ai.c and its ai_*.c themselves built into tools/filefuzz (build.py's stubs answer the rest; the
   file read is the input, filefuzz's read_file), after track.c's reader of the same text (ff_aiw) gave the lines it
   walks. */
#include "../../game/ai.c"
#include "../../game/ai_drive.c"
#include "../../game/ai_field.c"
#include "../../game/ai_formation.c"
#include "../../game/ai_formwatch.c"
#include "../../game/ai_laps.c"
#include "../../game/ai_learn.c"
#include "../../game/ai_lines.c"
#include "../../game/ai_perf.c"
#include "../../game/ai_pits.c"
#include "../../game/ai_player.c"
#include "../../game/ai_reactions.c"
#include "../../game/ai_steps.c"
#include "../../game/ai_tick.c"
#include "../../game/ai_traffic.c"
#include "../../game/ai_walk.c"
#include "../../game/ai_yellow.c"

int ff_aiw_ai(void) {
    str_copy(g_gdb_path, sizeof(g_gdb_path), "GameData/Locations/Fuzz/Fuzz.gdb");
    aiw_lines();
    aiw_free();
    return 1;
}
