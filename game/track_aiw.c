/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's waypoints file (AIW) as the track reads it: the grid and its slots, the waypoints and the lines, the pit
   lanes, the start, the game's nearest waypoint (spec_aides 7.8), and what the race reads of the file. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* Slots are position then orientation (pitch, yaw, roll); only yaw is kept. */
static void aiw_slot(const char *p, float (*slots)[4], int *count) {
    float v[4];
    if (*count >= GRID_SLOTS) {
        return;
    }
    if (starts_key(p, "Pos=") && floats_after(p, "Pos=", v, 3) == 3) {
        slots[*count][0] = v[0];
        slots[*count][1] = v[1];
        slots[*count][2] = v[2];
        slots[*count][3] = 0;
    } else if (starts_key(p, "Ori=") && floats_after(p, "Ori=", v, 3) == 3) {
        slots[*count][3] = v[1];
        (*count)++;
    }
}

/* A line of [GRID]: GridIndex=i names the slot of the Pos and Ori lines that follow (0 to 103: the game leaves a
   larger index out). */
static void aiw_grid(const char *p) {
    float v[4];
    int i = g_grid_at >= 0 ? g_grid_at : g_grid_count;
    if (starts_key(p, "GridIndex=")) {
        g_grid_at = atoi(strchr(p, '=') + 1);
        return;
    }
    if (i < 0 || i >= GAME_FIELD_MAX || i >= GRID_SLOTS) return;
    if (starts_key(p, "Pos=") && floats_after(p, "Pos=", v, 3) == 3) {
        g_grid[i][0] = v[0];
        g_grid[i][1] = v[1];
        g_grid[i][2] = v[2];
        g_grid[i][3] = 0;
        g_grid_on[i] = v[0] != 0 || v[1] != 0 || v[2] != 0;
    } else if (starts_key(p, "Ori=") && floats_after(p, "Ori=", v, 3) == 3) {
        g_grid[i][3] = v[1];
        g_grid_on[i] |= v[0] != 0 || v[1] != 0 || v[2] != 0;
        if (g_grid_on[i] && i + 1 > g_grid_count) g_grid_count = i + 1;
        g_grid_at = -1;
    }
}

/* A line of [AUX]: LocationIndex=i names the place of the Pos and Ori lines that follow. As in the game, the places are
   kept by that index and cleared at the track's load: one the AIW does not give is the world's origin, heading 0
   (spec_safetycar 3.3.3). */
static void aiw_aux(const char *p) {
    float v[4], *place = g_aux_at >= 0 && g_aux_at < AUX_PLACES ? g_aux[g_aux_at] : 0;
    if (starts_key(p, "LocationIndex=")) {
        g_aux_at = atoi(strchr(p, '=') + 1);
    } else if (place && starts_key(p, "Pos=") && floats_after(p, "Pos=", v, 3) == 3) {
        memcpy(place, v, 3 * sizeof(float));
        g_aux_given |= 1u << g_aux_at;
    } else if (place && starts_key(p, "Ori=") && floats_after(p, "Ori=", v, 3) == 3) {
        place[3] = v[1];
    }
}

/* A line of [ALTGRID], as [GRID]'s. */
static void aiw_altgrid(const char *p) {
    float v[4];
    int i = g_alt_at >= 0 ? g_alt_at : g_alt_next;
    if (starts_key(p, "GridIndex=")) {
        g_alt_at = atoi(strchr(p, '=') + 1);
        return;
    }
    if (i < 0 || i >= GAME_FIELD_MAX || i >= GRID_SLOTS) return;
    if (starts_key(p, "Pos=") && floats_after(p, "Pos=", v, 3) == 3) {
        g_alt[i][0] = v[0];
        g_alt[i][1] = v[1];
        g_alt[i][2] = v[2];
    } else if (starts_key(p, "Ori=") && floats_after(p, "Ori=", v, 3) == 3) {
        g_alt[i][3] = v[1];
        g_alt_next = i + 1;
        g_alt_at = -1;
    }
}

void track_set_start_loc(int loc) {
    g_start_loc = loc;
}

int track_start_loc(void) {
    return g_start_loc;
}

void ai_values_reset(void) {
    memset(&g_ai, 0, sizeof(g_ai));
    g_ai.lines = 1;
    g_ai.pit_path = 7;
    g_ai.worst = 0.8f;
    g_ai.mid = 1.0f;
    g_ai.best = 1.2f;
    g_ai.range = 0.1f;
    g_ai.slow = 1.0f;
    g_ai.lane = 4.5f;
    g_ai.stiff[0] = 1.0f;
    g_ai.stiff[1] = 1.0f;
    g_ai.stiff[2] = 0.9f;
}

static int one_float(const char *line, const char *key, float *out) {
    float v;
    char *end;
    const char *p;
    if (floats_after(line, key, &v, 1) == 1) {
        *out = v;
        return 1;
    }
    p = strchr(line, '=');
    if (!p) return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '(' || *p == '"') return 0;
    v = strtof(p, &end);
    if (end == p) return 0;
    *out = v;
    return 1;
}

/* Inside and outside lines as the game puts them (spec_safetycar 3.1). The game counts every line latitude from the dry
   line point E (wp_pos + wp_perp x dry) and stores wp_multipathlat from E as the file wrote it: a locked line
   (wp_lockedLats bit 1 inside, bit 2 outside) sits at the file's wp_path[0] + its value, measured from wp_pos, and
   stays there when the smoothing moves E (the game takes the move off the stored value). An unlocked line is rebuilt
   from E at each use: with wl' = width_l - 1.5 + dry and wr' = width_r - 1.5 - dry, the inside I = max(-wl', S >= wr' ?
   wr' - S : 0) and the outside X = min(I + S, wr'), S = LaneSpacing; with only the inside locked, the outside is that
   inside + S (within wr'). The result is kept from wp_pos, like x,y,z. */
static void resolve_line(Wp *w) {
    float spacing = g_ai.lane > 0 ? g_ai.lane : 4.5f;
    float edge_l = w->width_l - 1.5f + w->dry, edge_r = w->width_r - 1.5f - w->dry, in, out;
    if (w->locked & 1) {
        in = w->lock_in - w->dry;
    } else {
        in = spacing >= edge_r ? edge_r - spacing : 0;
        if (in < -edge_l) in = -edge_l;
    }
    if (w->locked & 2) out = w->lock_out - w->dry;
    else out = fminf(in + spacing, edge_r);
    w->inlat = w->dry + in;
    w->outlat = w->dry + out;
}

/* The line adjustment's move of a point (spec_ai_physics 15; ai_lines.c line_smooth): line 0 puts the dry line's point
   E of waypoint index at lat (from wp_pos): a locked inside or outside stays where the file put it (the game takes the
   move off wp_multipathlat, which counts from E), an unlocked one is rebuilt from the new E. Line 1 puts a locked
   inside at lat (from wp_pos), the outside following it when unlocked. The move stays for as long as the AIW is loaded:
   the game adds the moves of every build (each vehicle type at each session, the player's car each time it takes the
   track). Returns 0 for anything else. */
int track_line_move(int index, int line, float lat) {
    Wp *w;
    if (!g_wp || index < 0 || index >= g_wp_count) return 0;
    w = &g_wp[index];
    if (line == 0) {
        w->dry = lat;
        w->x = w->cx + w->px * lat;
        w->y = w->cy + w->py * lat;
        w->z = w->cz + w->pz * lat;
    } else if (line == 1 && (w->locked & 1)) {
        w->lock_in = lat;
    } else {
        return 0;
    }
    resolve_line(w);
    return 1;
}

unsigned track_lines_serial(void) {
    return g_lines_serial;
}

int track_pit_side(int index) {
    return index >= 0 && index < g_wp_count && g_wp[index].pit_side;
}

void wp_clear(void) {
    free(g_wp);
    g_wp = 0;
    g_wp_count = g_wp_cap = 0;
    g_lap_len = 0;
    g_lap_key = 0;
    g_pitlanes = 0;
    g_wp_span = 0;
    g_wp_open = 0;
}

/* The AIW's points, as many as the file has: the game makes its table of number_waypoints entries (0x1CC bytes each)
   and has no bound. */
static void wp_commit(void) {
    Wp *w;
    int i;
    if (!g_wp_open) return;
    g_wp_open = 0;
    if (g_wp_count >= g_wp_cap) {
        int cap = g_wp_cap ? g_wp_cap * 2 : 256;
        Wp *grown;
        grown = realloc(g_wp, (size_t)cap * sizeof(Wp));
        if (!grown) return;
        g_wp = grown;
        g_wp_cap = cap;
    }
    i = g_wp_count++;
    w = &g_wp[i];
    w->cx = g_wp_pos[0];
    w->cy = g_wp_pos[1];
    w->cz = g_wp_pos[2];
    w->px = g_wp_perp[0];
    w->py = g_wp_perp[1];
    w->pz = g_wp_perp[2];
    w->dry = g_wp_dry;
    w->wet = g_wp_wet;
    /* wp_multipathlat counts from E, the file's dry line: put it back on wp_pos. Without the key both are 0 from E. */
    w->lock_in = g_wp_dry + g_wp_in;
    w->lock_out = g_wp_dry + g_wp_out;
    w->inlat = w->lock_in;
    w->outlat = w->lock_out;
    w->width_l = g_wp_wl;
    w->width_r = g_wp_wr;
    w->far_l = g_wp_fl;
    w->far_r = g_wp_fr;
    w->cut_l = g_wp_cut_l;
    w->cut_r = g_wp_cut_r;
    w->coll_l = g_wp_coll_l;
    w->coll_r = g_wp_coll_r;
    w->nx = g_wp_normal[0];
    w->ny = g_wp_normal[1];
    w->nz = g_wp_normal[2];
    w->locked = (unsigned char)g_wp_locked;
    w->wpse = (unsigned char)g_wp_wpse;
    w->score = g_wp_score;
    w->path0 = g_wp_dry;
    w->glat = g_wp_glat;
    w->galpha = g_wp_galpha;
    w->x = w->cx + w->px * w->dry;
    w->y = w->cy + w->py * w->dry;
    w->z = w->cz + w->pz * w->dry;
    w->along = 0;
    w->prev = g_wp_prev;
    w->next = g_wp_next;
    w->link = g_wp_link;
    w->pit_to = -1;
    w->branch = (unsigned char)(g_wp_branch < 0 ? 0 : g_wp_branch > 255 ? 255 : g_wp_branch);
    w->nonpath = (unsigned char)(g_wp_bits & 1);
}

static void wp_begin(float x, float y, float z) {
    if (g_wp_open) wp_commit();
    g_wp_open = 1;
    g_wp_pos[0] = x;
    g_wp_pos[1] = y;
    g_wp_pos[2] = z;
    g_wp_perp[0] = g_wp_perp[1] = g_wp_perp[2] = 0;
    g_wp_dry = g_wp_wet = g_wp_in = g_wp_out = 0;
    g_wp_wl = g_wp_wr = g_wp_fl = g_wp_fr = 0;
    g_wp_cut_l = g_wp_cut_r = 0;
    g_wp_coll_l = g_wp_coll_r = 0;
    g_wp_normal[0] = g_wp_normal[2] = 0;
    g_wp_normal[1] = 1.0f;
    g_wp_locked = 0;
    g_wp_wpse = 0;
    g_wp_score = -1.0f;
    g_wp_glat = g_wp_galpha = 0;
    g_wp_prev = g_wp_next = g_wp_link = -1;
    g_wp_branch = 0;
    g_wp_bits = 0;
}

/* Distance along each chain, and which main point opens onto a pit branch. */
static void wp_finish(void) {
    unsigned char *seen;
    int i, scored = 1;
    wp_commit();
    g_lap_len = 0;
    if (!g_wp || g_wp_count <= 0) return;
    /* The lines as the file gives them, inside and outside from E (the game moves them later, per vehicle type:
       ai_lines.c line_smooth). */
    for (i = 0; i < g_wp_count; i++) resolve_line(&g_wp[i]);
    g_lines_serial++;
    /* A main point opens onto the waypoint its WP_PTRS third value names, when that one is on another branch: the game
       follows that link when the car has chosen the link's branch (spec_steer 0, spec_safetycar 2). */
    for (i = 0; i < g_wp_count; i++) {
        int link = g_wp[i].link;
        g_wp[i].pit_to = -1;
        if (g_wp[i].branch == 0 && link >= 0 && link < g_wp_count && g_wp[link].branch != 0) g_wp[i].pit_to = link;
        if (!(g_wp[i].score >= 0)) scored = 0;
    }
    /* The pit side of each point of a pit lane (at the end of the AIW's read, branch 1..pitlanes): from the point,
       along the lane, the first point whose WP_PTRS third value names a point of the lap, or whose next point is on the
       lap, gives where the lane joins it; the byte is set when that last lane point lies on the negative side of the
       joined point's wp_perp ((lane wp_pos - lap wp_pos) . wp_perp < 0). After 1000 steps, or a chain that ends, it
       stays 0. The Automap moves a car in the lane on such a point up, on any other point of a branch down. */
    for (i = 0; i < g_wp_count; i++) {
        int cur = i, join = -1, steps = 0;
        g_wp[i].pit_side = 0;
        if (g_wp[i].branch == 0 || g_wp[i].branch > g_pitlanes) continue;
        for (;;) {
            int l = g_wp[cur].link, n = g_wp[cur].next;
            if (l >= 0 && l < g_wp_count && g_wp[l].branch == 0) {
                join = l;
                break;
            }
            if (n < 0 || n >= g_wp_count) break;
            if (g_wp[n].branch == 0) {
                join = n;
                break;
            }
            if (++steps > 1000) break;
            cur = n;
        }
        if (join >= 0) {
            const Wp *a = &g_wp[cur], *b = &g_wp[join];
            g_wp[i].pit_side = (a->cx - b->cx) * b->px + (a->cy - b->cy) * b->py + (a->cz - b->cz) * b->pz < 0;
        }
    }
    seen = calloc((size_t)g_wp_count, 1);
    if (!seen) return;
    for (i = 0; i < g_wp_count; i++) {
        int cur = i, guard = 0;
        float dist = 0;
        if (seen[i]) continue;
        while (cur >= 0 && cur < g_wp_count && !seen[cur] && g_wp[cur].branch == g_wp[i].branch && guard++ < g_wp_count) {
            int nxt = g_wp[cur].next;
            float dx, dz;
            g_wp[cur].along = dist;
            seen[cur] = 1;
            if (nxt < 0 || nxt >= g_wp_count || g_wp[nxt].branch != g_wp[cur].branch || nxt == i) {
                if (nxt == i) {
                    dx = g_wp[nxt].x - g_wp[cur].x;
                    dz = g_wp[nxt].z - g_wp[cur].z;
                    dist += sqrtf(dx * dx + dz * dz);
                }
                if (g_wp[i].branch == 0 && dist > g_lap_len) g_lap_len = dist;
                break;
            }
            dx = g_wp[nxt].x - g_wp[cur].x;
            dz = g_wp[nxt].z - g_wp[cur].z;
            dist += sqrtf(dx * dx + dz * dz);
            cur = nxt;
        }
    }
    free(seen);
    /* Lap distance and lap as the game has them (spec_safetycar 3.5.2): along is the point's wp_score distance into the
       lap, from 0 near the timing line up to lap_length, the AIW's lap, which the game uses as the track length
       (results' TrackLength, automap, the HUD's flag icons 100 m from the line, lap distance wrap, queue position n x L
       + s). A car's lap distance is the wp_score of its waypoint plus its projection along the waypoints. Port's
       fallback for an AIW without these keys (none installed): the dry line summed from point 0, pit points taking the
       distance of their link; the game would keep its defaults (a 3 m lap). */
    if (scored) {
        for (i = 0; i < g_wp_count; i++) g_wp[i].along = g_wp[i].score;
    } else {
        for (i = 0; i < g_wp_count; i++) {
            int link = g_wp[i].link;
            if (g_wp[i].branch != 0 && link >= 0 && link < g_wp_count) g_wp[i].along = g_wp[link].along;
        }
    }
    if (g_lap_key > 1.0f) g_lap_len = g_lap_key;
}

/* An AIW line of a waypoint (its wp_ keys), or the lap's length and the pit lanes' count; 0 when the line is none of
   these. */
static int aiw_point_line(const char *p) {
    float v[4];
    if (starts_key(p, "wp_pos=") && floats_after(p, "wp_pos=", v, 3) == 3) {
        wp_begin(v[0], v[1], v[2]);
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_perp=") && floats_after(p, "wp_perp=", v, 3) == 3) {
        g_wp_perp[0] = v[0];
        g_wp_perp[1] = v[1];
        g_wp_perp[2] = v[2];
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_path=")) {
        int n = floats_after(p, "wp_path=", v, 2);
        if (n >= 1) g_wp_dry = v[0];
        if (n >= 2) g_wp_wet = v[1];
        if (n >= 1) return 1;
    }
    if (g_wp_open && starts_key(p, "wp_multipathlat=") && floats_after(p, "wp_multipathlat=", v, 2) == 2) {
        g_wp_in = v[0];
        g_wp_out = v[1];
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_score=") && floats_after(p, "wp_score=", v, 2) == 2) {
        g_wp_score = v[1];
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_galpha=") && floats_after(p, "wp_galpha=", v, 1) == 1) {
        g_wp_galpha = v[0];
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_groove_lat=") && floats_after(p, "wp_groove_lat=", v, 1) == 1) {
        g_wp_glat = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "lap_length=") && one_float(p, "lap_length=", &v[0])) {
        g_lap_key = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "pitlanes=") && one_float(p, "pitlanes=", &v[0])) {
        g_pitlanes = file_ftoi(v[0]);
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_width=")) {
        int nw = floats_after(p, "wp_width=", v, 4);
        if (nw >= 2) {
            g_wp_wl = v[0];
            g_wp_wr = v[1];
            g_wp_fl = nw >= 3 ? v[2] : 0;
            g_wp_fr = nw >= 4 ? v[3] : 0;
            return 1;
        }
    }
    /* wp_dwidth: collision left, collision right, cut left, cut right (the AIW's own comment); the cut margins make
       the steward's cut track limits (spec_penalites 3.2). */
    if (g_wp_open && starts_key(p, "wp_dwidth=")) {
        int nd = floats_after(p, "wp_dwidth=", v, 4);
        g_wp_coll_l = nd >= 1 ? v[0] : 0;
        g_wp_coll_r = nd >= 2 ? v[1] : 0;
        g_wp_cut_l = nd >= 3 ? v[2] : 0;
        g_wp_cut_r = nd >= 4 ? v[3] : 0;
        if (nd >= 1) return 1;
    }
    if (g_wp_open && starts_key(p, "wp_normal=") && floats_after(p, "wp_normal=", v, 3) == 3) {
        g_wp_normal[0] = v[0];
        g_wp_normal[1] = v[1];
        g_wp_normal[2] = v[2];
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_lockedLats=")) {
        int bits = 0;
        ints_after(p, "wp_lockedLats=", &bits, 1);
        g_wp_locked = bits;
        return 1;
    }
    return 0;
}

/* An AIW line of the track's AI and weather: the adjusts, the fog and the wet band, the groove, the range; 0 when
   the line is none of these. */
static int aiw_track_line(const char *p) {
    float v[4];
    if (!g_wp_open && starts_key(p, "WorstAdjust=") && one_float(p, "WorstAdjust=", &v[0])) {
        if (v[0] < 0.80000001f) v[0] = 0.80000001f;
        g_ai.worst = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "MidAdjust=") && one_float(p, "MidAdjust=", &g_ai.mid)) return 1;
    /* The weather's fog and wet band (spec_meteo 3.4, 4.4); the colours and RainyDarkness are kept for the log. */
    if (!g_wp_open && starts_key(p, "IntermediateFogLevel=") && one_float(p, "IntermediateFogLevel=", &v[0])) {
        g_wfog.level = v[0];
        g_wfog.have_level = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "IntermediateFogPlanes=") && floats_after(p, "IntermediateFogPlanes=", v, 2) == 2) {
        g_wfog.inter[0] = v[0];
        g_wfog.inter[1] = v[1];
        g_wfog.have_inter = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "RainyFogPlanes=") && floats_after(p, "RainyFogPlanes=", v, 2) == 2) {
        g_wfog.rainy[0] = v[0];
        g_wfog.rainy[1] = v[1];
        g_wfog.have_rainy = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "FogDensity=") && floats_after(p, "FogDensity=", v, 2) == 2) {
        g_wfog.dens[0] = v[0];
        g_wfog.dens[1] = v[1];
        g_wfog.have_dens = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "IntermediateFogColor=") && floats_after(p, "IntermediateFogColor=", v, 3) == 3) {
        memcpy(g_wfog.inter_color, v, sizeof(g_wfog.inter_color));
        g_wfog.have_inter_color = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "RainyFogColor=") && floats_after(p, "RainyFogColor=", v, 3) == 3) {
        memcpy(g_wfog.rainy_color, v, sizeof(g_wfog.rainy_color));
        g_wfog.have_rainy_color = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "RainyDarkness=") && floats_after(p, "RainyDarkness=", v, 2) == 2) {
        g_wfog.darkness[0] = v[0];
        g_wfog.darkness[1] = v[1];
        g_wfog.have_darkness = 1;
        return 1;
    }
    if (!g_wp_open && starts_key(p, "GrooveWidth=") && one_float(p, "GrooveWidth=", &v[0])) {
        g_wfog.groove_dry = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "GrooveHeightOffset=") && one_float(p, "GrooveHeightOffset=", &v[0])) {
        g_wfog.groove_h = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "GrooveWidthWet=") && one_float(p, "GrooveWidthWet=", &v[0])) {
        g_wfog.groove_wet = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "BestAdjust=") && one_float(p, "BestAdjust=", &v[0])) {
        if (v[0] > 1.2f) v[0] = 1.2f;
        g_ai.best = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "AIRange=") && one_float(p, "AIRange=", &g_ai.range)) return 1;
    if (!g_wp_open && starts_key(p, "slowwhenpushed=") && one_float(p, "slowwhenpushed=", &v[0])) {
        if (v[0] < 0) v[0] = 0;
        if (v[0] > 1.0f) v[0] = 1.0f;
        g_ai.slow = v[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "LaneSpacing=") && one_float(p, "LaneSpacing=", &g_ai.lane)) return 1;
    return 0;
}

/* An AIW line of the fuel's use, the driving lines and the pit lane paths, the braking's stiffness, or a waypoint's
   lists and links; 0 when the line is none of these. */
static int aiw_list_line(const char *p) {
    float v[4];
    if (starts_key(p, "FuelUse=") && one_float(p, "FuelUse=", &g_ai.fuel_use)) return 1;
    if (starts_key(p, "drivinglines=")) {
        float dl = 1.0f;
        if (one_float(p, "drivinglines=", &dl)) g_ai.lines = file_ftoi(dl);
        return 1;
    }
    if (!g_wp_open && starts_key(p, "pitlanepaths=")) {
        /* Two integers (defaults 7 and 9): the first is the line asked for at the XPITIN line and on the way out of
           a stall; no AI function reads the second. */
        int v2[2] = {7, 9};
        if (ints_after(p, "pitlanepaths=", v2, 2) >= 1) g_ai.pit_path = v2[0];
        return 1;
    }
    if (!g_wp_open && starts_key(p, "AIBrakingStiffness=")) {
        int ns = floats_after(p, "AIBrakingStiffness=", v, 3);
        if (ns >= 1) g_ai.stiff[0] = v[0];
        if (ns >= 2) g_ai.stiff[1] = v[1];
        if (ns >= 3) g_ai.stiff[2] = v[2];
        if (ns >= 1) return 1;
    }
    if (g_wp_open && starts_key(p, "wp_wpse=")) {
        /* The waypoint's speed event: 1 or 7 make it the pit lane's limit for good (kept as 1: its speed pointer on
           Vp, its deadline infinite), anything else none. */
        int e = 0;
        ints_after(p, "wp_wpse=", &e, 1);
        g_wp_wpse = e == 1 || e == 7;
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_bitfields=")) {
        ints_after(p, "wp_bitfields=", &g_wp_bits, 1);
        return 1;
    }
    if (!g_wp_open && starts_key(p, "waypointspan=") && one_float(p, "waypointspan=", &v[0])) {
        g_wp_span = v[0];
        return 1;
    }
    if (g_wp_open && starts_key(p, "wp_branchID=")) {
        int b = 0;
        ints_after(p, "wp_branchID=", &b, 1);
        g_wp_branch = b;
        return 1;
    }
    if (g_wp_open && starts_key(p, "WP_PTRS=")) {
        int q[4] = {-1, -1, -1, 0};
        if (ints_after(p, "WP_PTRS=", q, 4) >= 2) {
            g_wp_prev = q[0];
            g_wp_next = q[1];
            g_wp_link = q[2];
        }
        wp_commit();
        return 1;
    }
    return 0;
}

/* A line of the [PITS] section: a team's index, its pit's and its garages' places; the team the lines after it
   belong to. */
static int aiw_pits_line(const char *p, int team) {
    float v[4];
if (starts_key(p, "TeamIndex=")) {
    /* TeamIndex=0 has no parentheses; TeamIndex=(0) is accepted too. */
    const char *q = strchr(p, '=');
    char *end = 0;
    float tv;
    if (!q) return team;
    q = skip_blanks(q + 1);
    if (*q == '(') q++;
    tv = strtof(q, &end);
    if (end == q) return team;
    team = file_ftoi(tv);
    if (team >= 0 && team < PIT_SLOTS && team >= g_pit_count) g_pit_count = team + 1;
} else if (team < 0 || team >= PIT_SLOTS) {
    return team;
} else if (starts_key(p, "PitPos=") && floats_after(p, "PitPos=", v, 3) == 3) {
    memcpy(g_pit[team], v, 3 * sizeof(float));
    g_pit_valid[team] |= v[0] != 0 || v[2] != 0;
} else if (starts_key(p, "PitOri=") && floats_after(p, "PitOri=", v, 3) == 3) {
    g_pit[team][3] = v[1];
    g_pit_valid[team] |= v[0] != 0 || v[1] != 0 || v[2] != 0;
} else if (starts_key(p, "GarPos=") && floats_after(p, "GarPos=", v, 4) == 4 && v[0] >= 0 && v[0] < GARAGE_SPOTS) {
    int s = (int)v[0];
    memcpy(g_garage[team][s], v + 1, 3 * sizeof(float));
    g_garage_valid[team][s] |= v[1] != 0 || v[3] != 0;
} else if (starts_key(p, "GarOri=") && floats_after(p, "GarOri=", v, 4) == 4 && v[0] >= 0 && v[0] < GARAGE_SPOTS) {
    int s = (int)v[0];
    g_garage[team][s][3] = v[2];
    g_garage_valid[team][s] |= v[1] != 0 || v[2] != 0 || v[3] != 0;
}
    return team;
}

void parse_aiw(const char *text) {
    const char *cursor = text;
    enum { SEC_OTHER, SEC_GRID, SEC_ALTGRID, SEC_TELEPORT, SEC_PITS, SEC_AUX } sec = SEC_OTHER;
    int team = -1;
    wp_clear();
    ai_values_reset();
    while (*cursor) {
        char line[256];
        const char *p;
        cursor = next_line_uncommented(cursor, line, sizeof(line));
        p = skip_blanks(line);
        if (aiw_point_line(p)) continue;
        if (aiw_track_line(p)) continue;
        if (aiw_list_line(p)) continue;
        if (*p == '[') {
            sec = strncasecmp(p, "[GRID]", 6) == 0       ? SEC_GRID
                  : strncasecmp(p, "[ALTGRID]", 9) == 0  ? SEC_ALTGRID
                  : strncasecmp(p, "[TELEPORT]", 10) == 0 ? SEC_TELEPORT
                  : strncasecmp(p, "[PITS]", 6) == 0      ? SEC_PITS
                  : strncasecmp(p, "[AUX]", 5) == 0       ? SEC_AUX
                                                          : SEC_OTHER;
            continue;
        }
        if (starts_key(p, "startinggrid=")) {
            g_grid_size = atoi(strchr(p, '=') + 1);
            continue;
        }
        if (sec == SEC_GRID) {
            aiw_grid(p);
        } else if (sec == SEC_ALTGRID) {
            aiw_altgrid(p);
        } else if (sec == SEC_TELEPORT) {
            aiw_slot(p, g_teleport, &g_teleport_count);
        } else if (sec == SEC_AUX) {
            aiw_aux(p);
        } else if (sec == SEC_PITS) {
            team = aiw_pits_line(p, team);
        }
    }
    wp_finish();
}

int sibling(const char *gdb_path, const char *ext, char *out, size_t cap) {
    char dir[PATH_CAP];
    char name[96];
    const char *slash = strrchr(gdb_path, '/');
    char *dot;
    parent_of(gdb_path, dir, sizeof(dir));
    str_copy(name, sizeof(name), slash ? slash + 1 : gdb_path);
    dot = strrchr(name, '.');
    if (dot) {
        *dot = 0;
    }
    if (strlen(name) + strlen(ext) + 1 >= sizeof(name)) {
        return 0;
    }
    strcat(name, ext);
    return find_ci(dir, name, out, cap);
}

int track_line_count(void) {
    return g_wp_count;
}

int track_pitlanes(void) {
    return g_pitlanes;
}

float track_lap_length(void) {
    return g_lap_len;
}

int track_line(int index, TrackPoint *out) {
    const Wp *w;
    if (!out || !g_wp || index < 0 || index >= g_wp_count) return 0;
    w = &g_wp[index];
    out->x = w->x;
    out->y = w->y;
    out->z = w->z;
    out->along = w->along;
    out->next = w->next;
    out->prev = w->prev;
    out->link = w->link;
    out->pit_to = w->pit_to;
    out->branch = w->branch;
    out->px = w->px;
    out->py = w->py;
    out->pz = w->pz;
    out->dry = w->dry;
    out->wet = w->wet;
    out->in_lat = w->inlat;
    out->out_lat = w->outlat;
    out->width_l = w->width_l;
    out->width_r = w->width_r;
    out->far_l = w->far_l;
    out->far_r = w->far_r;
    out->cut_l = w->width_l + w->cut_l;
    out->cut_r = w->width_r + w->cut_r;
    out->coll_l = w->coll_l;
    out->coll_r = w->coll_r;
    out->nx = w->nx;
    out->ny = w->ny;
    out->nz = w->nz;
    out->path0 = w->path0;
    out->groove_lat = w->glat;
    out->galpha = w->galpha;
    out->locked = w->locked;
    out->wpse = w->wpse;
    return 1;
}

int track_line_at(int index, float lat, TrackPoint *out) {
    Wp w;
    if (!track_line(index, out)) return 0;
    if (lat == out->dry) return 1;
    /* The line point E moved to lat (spec_meteo 6.2): a locked inside or outside stays where the file put it, an
       unlocked one is rebuilt from the new E (resolve_line). */
    w = g_wp[index];
    w.dry = lat;
    resolve_line(&w);
    out->x = w.cx + w.px * lat;
    out->y = w.cy + w.py * lat;
    out->z = w.cz + w.pz * lat;
    out->dry = lat;
    out->in_lat = w.inlat;
    out->out_lat = w.outlat;
    return 1;
}

/* Port, for the scans over every waypoint: the x, z and branch track_line (use_lat 0) or track_line_at (lat) gives,
   the same arithmetic, without the rest of the point. */
int track_line_xz(int index, int use_lat, float lat, float *x, float *z, int *branch) {
    const Wp *w;
    if (!g_wp || index < 0 || index >= g_wp_count) return 0;
    w = &g_wp[index];
    *branch = w->branch;
    if (!use_lat || lat == w->dry) {
        *x = w->x;
        *z = w->z;
    } else {
        *x = w->cx + w->px * lat;
        *z = w->cz + w->pz * lat;
    }
    return 1;
}

/* ---------- The game's nearest waypoint (spec_aides 7.8) ---------- */

/* How far p lies out of waypoint w's box, measured from its wp_pos: the lateral overshoot past its road widths (road)
   or its collision widths, then the overshoot along the segment to the next and to the previous waypoint past 0.51 of
   that segment, the largest of the three, or the two combined as a distance when the lateral one and the larger of the
   two along the segments are both positive; then its height off the waypoint's plane (wp_normal) less 3 m when that is
   larger. Negative: inside. 50 when a neighbour lies on the waypoint (or there is none). */
static float wp_box_out(int i, const float p[3], int road) {
    const Wp *w = &g_wp[i];
    float r[3], lat, side, e, along = 0, vert;
    int k;
    r[0] = p[0] - w->cx;
    r[1] = p[1] - w->cy;
    r[2] = p[2] - w->cz;
    lat = r[0] * w->px + r[1] * w->py + r[2] * w->pz;
    if (lat >= 0) side = lat - (road ? w->width_r : w->coll_r);
    else side = -(lat + (road ? w->width_l : w->coll_l));
    e = side;
    for (k = 0; k < 2; k++) {
        int j = k ? w->prev : w->next;
        const Wp *q;
        float s[3], l, a;
        if (j < 0 || j >= g_wp_count) return 50.0f;
        q = &g_wp[j];
        s[0] = q->cx - w->cx;
        s[1] = q->cy - w->cy;
        s[2] = q->cz - w->cz;
        l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        if (l == 0.0f) return 50.0f;
        a = (s[0] * r[0] + s[1] * r[1] + s[2] * r[2]) / l - 0.51f * l;
        if (a > e) e = a;
        if (k == 0 || a > along) along = a;
    }
    if (along > 0 && side > 0) e = sqrtf(side * side + along * along);
    vert = fabsf(r[0] * w->nx + r[1] * w->ny + r[2] * w->nz) - 3.0f;
    return vert > e ? vert : e;
}

/* Whether the full search takes a waypoint: the lap and the first pit lane, the second only when the AIW has more than
   one (pitlanes); never the stalls' and the grid's stubs. */
static int wp_searched(const Wp *w) {
    return w->branch < 2 || (g_pitlanes > 1 && w->branch == 2);
}

static float wp_d3(const Wp *w, const float p[3]) {
    float dx = p[0] - w->cx, dy = (p[1] - w->cy) * 4.0f, dz = p[2] - w->cz;
    return dx * dx + dz * dz + dy * dy;
}

int track_nearest_wp(const float p[3], int hint, int road) {
    int n = g_wp_count, best = -1, boxbest = -1, k;
    float dbest = 3.4028235e38f, ebest = 1.0e9f, lim = 3.4028235e38f;
    if (!g_wp || n <= 0) return -1;
    if (hint >= 0 && hint < n) {
        /* From last time's waypoint: on by the next ones while the horizontal distance falls, then back from its previous
           one likewise; the result kept when its box holds the point. */
        float dh, dx, dz;
        int cur;
        best = hint;
        dx = p[0] - g_wp[hint].cx;
        dz = p[2] - g_wp[hint].cz;
        dh = dx * dx + dz * dz;
        for (cur = g_wp[hint].next; cur >= 0 && cur < n;) {
            int nx = g_wp[cur].next;
            float d;
            if (nx < 0 || nx == cur) break;
            dx = p[0] - g_wp[cur].cx;
            dz = p[2] - g_wp[cur].cz;
            d = dx * dx + dz * dz;
            if (d >= dh) break;
            best = cur;
            dh = d;
            cur = nx;
        }
        for (cur = g_wp[hint].prev; cur >= 0 && cur < n;) {
            int pv = g_wp[cur].prev, nearer;
            float d;
            if (pv < 0 || pv == cur) break;
            dx = p[0] - g_wp[cur].cx;
            dz = p[2] - g_wp[cur].cz;
            d = dx * dx + dz * dz;
            nearer = d < dh;
            dh = d;
            if (!nearer) break;
            best = cur;
            cur = pv;
        }
        ebest = wp_box_out(best, p, road);
        if (ebest < 0) return best;
        dbest = wp_d3(&g_wp[best], p);
        lim = (ebest + 30.0f) * (ebest + 30.0f);
        boxbest = best;
    }
    /* Every waypoint the search takes, by a distance in which the height counts four times: the nearest, and, while no
       box holds the point, the one whose box is overshot least among those within that overshoot + 30 m. */
    for (k = 0; k < n; k++) {
        const Wp *w = &g_wp[k];
        int ok = wp_searched(w);
        float d = wp_d3(w, p);
        if (d < dbest) {
            if (!ok) continue;
            dbest = d;
            best = k;
        }
        if (ebest > 0 && d < lim) {
            float e = wp_box_out(k, p, road);
            if (ebest >= e && ok) {
                boxbest = k;
                ebest = e;
                lim = (e + 30.0f) * (e + 30.0f);
            }
        }
    }
    if (best < 0) return boxbest;
    return wp_box_out(best, p, road) >= 0 ? boxbest : best;
}

void track_ai(TrackAi *out) {
    if (!out) return;
    *out = g_ai;
}

int track_pit_valid(int team) {
    return team >= 0 && team < g_pit_count && g_pit_valid[team];
}

int track_garage(int team, int spot, float pos[3], float *yaw) {
    if (team < 0 || team >= g_pit_count || spot < 0 || spot >= GARAGE_SPOTS || !g_garage_valid[team][spot]) {
        return 0;
    }
    memcpy(pos, g_garage[team][spot], 3 * sizeof(float));
    *yaw = g_garage[team][spot][3];
    return 1;
}

int track_reverse_pits(void) {
    return g_reverse_pits;
}

int track_pit_count(void) {
    return g_pit_count;
}

int track_teleport(int index, float pos[3], float *yaw) {
    return slot_of(g_teleport, g_teleport_count, index, pos, yaw);
}

int track_aux(int index, float pos[3], float *yaw) {
    return slot_of(g_aux, AUX_PLACES, index, pos, yaw) && (g_aux_given & (1u << index)) != 0;
}

float track_lens_fov(float fov_y) {
    return fov_y > 1.0f ? fov_y : g_scene.fov_y;
}

void track_set_lens(float fov_y, float near_plane) {
    g_lens_fov = fov_y;
    g_lens_near = near_plane;
}

float track_main_view_far(void) {
    return g_main_view_far;
}

void track_set_view_range(float far_plane, float lod_mult) {
    g_lens_far = far_plane > 0 ? far_plane : 0;
    g_lod_mul = lod_mult > 0.01f ? 1.0f / (lod_mult * lod_mult) : 1.0f;
}

void track_set_mirror_lens(float fov_x, float fov_y, float near_plane, float far_plane) {
    /* The horizontal field follows the target's aspect from the vertical one (spec_perf 1.5): Rearview Width only
       shapes the mirror at load, so fov_x is not used. */
    (void)fov_x;
    g_lens_fov_x = 0;
    g_lens_fov = fov_y;
    g_lens_near = near_plane > 0 ? near_plane : g_rear_near;
    g_lens_far = far_plane > 0 ? far_plane : g_rear_far;
    g_lod_mul = 4.0f; /* rear view LOD scale 0.5 */
    g_mirror_next = 1;
}

void track_set_camera_up(const float *up) {
    if (!up) {
        g_cam_up_on = 0;
        return;
    }
    g_cam_up[0] = up[0];
    g_cam_up[1] = up[1];
    g_cam_up[2] = up[2];
    g_cam_up_on = 1;
}
