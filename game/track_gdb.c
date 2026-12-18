/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The GDB (spec_circuits 2), its weather block and the time of day's keys, the terrain (TDF, spec_circuits 3) and
   the ground's meshes and their cache. */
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
#include "jobs.h"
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

/* ---------- the GDB (spec_circuits 2) ---------- Read as a tree: the head block (named after the track) holds the
   track's keys; Weather, Qualifying, RaceEvents, PitStopStrategies... are sub-blocks for their own readers. */

#define GDB_KEYS 224
typedef struct GdbKey {
    char name[40];
    char text[72];
} GdbKey;
static GdbKey *g_gdb_keys;
static int g_gdb_key_count;
static int g_track_oval;
/* The session blocks of the first Weather block, in the file's order (spec_annexes_physique 6.7, spec_meteo 12): the
   session (0 test day .. 7 race), the value of its line ("Race = 50": a share of the race's length; none or <= 0: 100),
   the keys found, their values and the Minute / Lap steps (a Lap step keeps its count until the lap is known); a step
   takes the Conditions and AmbientTemp that follow its line (in its own braces, or up to the next step). */
#define WX_BLOCKS 32
static struct {
    int session, value;
    int found, has_cond, has_on, has_off, has_air, has_track, has_tw;
    float tw;           /* TrackWetness: both wetnesses, before OnPathWetness and OffPathWetness (the game's order) */
    int step_open, step_braced;
    /* Per step in the file's order: a Lap step, its own Conditions / AmbientTemp (in its braces), and a key other than a
       step between it and the next one (the game's chain ends there). */
    unsigned char lap[WEATHER_STEPS], own_cond[WEATHER_STEPS], own_air[WEATHER_STEPS], brk[WEATHER_STEPS];
    WeatherBlock b;
} g_weather[WX_BLOCKS];
static int g_weather_n;

int track_is_oval(void) {
    return g_track_oval;
}

static const GdbKey *gdb_key(const char *key) {
    int i;
    for (i = 0; i < g_gdb_key_count; i++) {
        if (strcasecmp(g_gdb_keys[i].name, key) == 0) return &g_gdb_keys[i];
    }
    return 0;
}

void gdb_put(const char *key, const char *text) {
    GdbKey *k;
    if (!g_gdb_keys || g_gdb_key_count >= GDB_KEYS || gdb_key(key)) return;
    k = &g_gdb_keys[g_gdb_key_count++];
    str_copy(k->name, sizeof(k->name), key);
    str_copy(k->text, sizeof(k->text), text);
}

float track_gdb_value(const char *key, float fallback) {
    const GdbKey *k = gdb_key(key);
    char *end;
    float f;
    if (!k) return fallback;
    f = strtof(k->text, &end);
    if (end == k->text) return fallback;
    /* "14:30" (session start times) reads as hours with the minutes. */
    if (*end == ':') f += strtof(end + 1, 0) / 60.0f;
    return f;
}

int track_gdb_text(const char *key, char *out, size_t cap) {
    const GdbKey *k = gdb_key(key);
    if (!k || !out || !cap) return 0;
    str_copy(out, cap, k->text);
    return 1;
}

int track_gdb_tuple(const char *key, float *out, int n) {
    const GdbKey *k = gdb_key(key);
    const char *p;
    int i;
    if (!k || !(p = strchr(k->text, '('))) return 0;
    p++;
    for (i = 0; i < n; i++) {
        char *end;
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        out[i] = strtof(p, &end);
        if (end == p) return i;
        p = end;
    }
    return n;
}

int track_weather_block(int session, float time_scale, float lap_s, WeatherBlock *out) {
    /* The names tried: the session's, then by session Qualify / Practice1 (practice), Practice1 (qualifying), Race /
       Qualify (warm-up), Qualify (practice 1, race), and Race last; the test day only its own and Race. */
    static const int k_order[8][4] = {{0, 7, -1, -1}, {1, 5, 7, -1}, {2, 1, 5, 7}, {3, 5, 1, 7}, {4, 5, 1, 7}, {5, 1, 7, -1},
                                      {6, 7, 5, 7}, {7, 5, 7, -1}};
    int i, s = session < 0 || session > 7 ? 7 : session;
    if (!(lap_s >= 16.0f && lap_s <= 1024.0f)) lap_s = 92.0f;
    for (i = 0; i < 4; i++) {
        int name = k_order[s][i], b = -1, j, best, thr;
        if (name < 0) continue;
        for (j = 0; j < g_weather_n && b < 0; j++) {
            if (g_weather[j].session == name) b = j;
        }
        if (b < 0) continue;
        /* Among the blocks of that name, the first, or a later one whose share is at least 100 / s (s the session's time
           scale, at least 1) and smaller than the one kept. */
        best = g_weather[b].value;
        thr = (int)(100.0f / (time_scale < 1.0f ? 1.0f : time_scale) + 0.5f);
        for (j = b + 1; j < g_weather_n; j++) {
            if (g_weather[j].session == name && g_weather[j].value >= thr && g_weather[j].value < best) {
                b = j;
                best = g_weather[j].value;
            }
        }
        if (out) {
            const WeatherBlock *src = &g_weather[b].b;
            int k, first = -1, n = 0;
            float air, cond;
            /* Start values: clouds, rain, wetnesses 0, air 20, track 21.5 (spec 6.7): TrackWetness both, then
               OnPathWetness and OffPathWetness, w_off raised to w_on; the track air + 1.5 with AmbientTemp, TrackTemp
               last; no Conditions: 0.30, the starting value of the reader. */
            memset(out, 0, sizeof(*out));
            out->cond = g_weather[b].has_cond ? src->cond : 0.30f;
            out->wet_on = g_weather[b].has_tw ? g_weather[b].tw : 0;
            out->wet_off = out->wet_on;
            if (g_weather[b].has_on) out->wet_on = src->wet_on;
            if (g_weather[b].has_off) out->wet_off = src->wet_off;
            if (out->wet_on > out->wet_off) out->wet_off = out->wet_on;
            out->air = g_weather[b].has_air ? src->air : 20.0f;
            out->track = g_weather[b].has_air ? out->air + 1.5f : 21.5f;
            if (g_weather[b].has_track) out->track = src->track;
            /* The chain of steps: from the first Minute (else the first Lap), each with the values of the one before
               and those of its braces, Minute m at 60 m s, Lap n at n reference laps (+0xD8 at the line, 16 to 1024 s,
               else 92 s); a key of the block between two steps ends it. */
            for (k = 0; k < src->nsteps && first < 0; k++) {
                if (!g_weather[b].lap[k]) first = k;
            }
            for (k = 0; k < src->nsteps && first < 0; k++) {
                if (g_weather[b].lap[k]) first = k;
            }
            air = out->air;
            cond = out->cond;
            for (k = first; k >= 0 && k < src->nsteps && n < WEATHER_STEPS; k++) {
                if (g_weather[b].own_air[k]) air = src->step[k].air;
                if (g_weather[b].own_cond[k]) cond = src->step[k].cond;
                out->step[n].t = src->step[k].t * (g_weather[b].lap[k] ? lap_s : 60.0f);
                out->step[n].air = air;
                out->step[n].cond = cond;
                n++;
                if (g_weather[b].brk[k]) break;
            }
            out->nsteps = n;
        }
        return 1;
    }
    return 0;
}

/* One key of a session's sub-block of Weather (depth: 3 the session's block, 4 a step's braces). The block's keys are
   its first ones of each name; a step's Conditions and AmbientTemp are those of its braces; any other key of the block
   after a step ends the chain of steps there (chained at the block's choice). */
static void weather_key(int i, const char *key, const char *val, int depth) {
    WeatherBlock *b = &g_weather[i].b;
    int in_step = depth == 4 && g_weather[i].step_braced && b->nsteps > 0, k = b->nsteps - 1;
    float v;
    g_weather[i].found = 1;
    if (depth == 3 && (strcasecmp(key, "Minute") == 0 || strcasecmp(key, "Lap") == 0)) {
        if (b->nsteps >= WEATHER_STEPS) return;
        k = b->nsteps++;
        g_weather[i].lap[k] = strcasecmp(key, "Minute") != 0;
        g_weather[i].own_cond[k] = g_weather[i].own_air[k] = g_weather[i].brk[k] = 0;
        b->step[k].t = strtof(val, 0);
        b->step[k].air = 20.0f;
        b->step[k].cond = 0;
        g_weather[i].step_open = 1;
        g_weather[i].step_braced = 0;
        return;
    }
    if (depth == 3 && b->nsteps > 0) g_weather[i].brk[b->nsteps - 1] = 1;
    if (depth == 4 && !in_step) return;
    if (strcasecmp(key, "Conditions") == 0) {
        if ((v = weather_conditions_of(val)) < 0) return;
        if (in_step) {
            b->step[k].cond = v;
            g_weather[i].own_cond[k] = 1;
        } else if (!g_weather[i].has_cond) {
            b->cond = v;
            g_weather[i].has_cond = 1;
        }
    } else if (strcasecmp(key, "AmbientTemp") == 0) {
        v = strtof(val, 0);
        if (in_step) {
            b->step[k].air = v;
            g_weather[i].own_air[k] = 1;
        } else if (!g_weather[i].has_air) {
            b->air = v;
            g_weather[i].has_air = 1;
        }
    } else if (in_step) {
        return;
    } else if (strcasecmp(key, "TrackTemp") == 0) {
        if (g_weather[i].has_track) return;
        b->track = strtof(val, 0);
        g_weather[i].has_track = 1;
    } else if (strcasecmp(key, "TrackWetness") == 0) {
        if (g_weather[i].has_tw || (v = weather_wetness_of(val)) < 0) return;
        g_weather[i].has_tw = 1;
        g_weather[i].tw = v;
    } else if (strcasecmp(key, "OnPathWetness") == 0) {
        if (g_weather[i].has_on || (v = weather_wetness_of(val)) < 0) return;
        b->wet_on = v;
        g_weather[i].has_on = 1;
    } else if (strcasecmp(key, "OffPathWetness") == 0) {
        if (g_weather[i].has_off || (v = weather_wetness_of(val)) < 0) return;
        b->wet_off = v;
        g_weather[i].has_off = 1;
    }
}

/* The GDB as a tree: head keys, the Weather block of each session with its Minute / Lap steps. */
static void gdb_load(const char *gdb_path) {
    static const char *const k_sessions[8] = {"TestDay", "Practice1", "Practice2", "Practice3", "Practice4", "Qualify", "Warmup", "Race"};
    char names[8][40], pending[64] = "", pending_val[32] = "";
    uint8_t *text = 0;
    size_t size = 0;
    const char *p;
    int depth = 0, i, wx_seen = 0, wx_cur = -1;
    g_gdb_key_count = 0;
    g_gdb_name[0] = 0;
    g_track_oval = 0;
    memset(g_weather, 0, sizeof(g_weather));
    g_weather_n = 0;
    g_tod.loaded = 0;
    if (!g_gdb_keys) g_gdb_keys = calloc(GDB_KEYS, sizeof(GdbKey));
    if (!read_file(gdb_path, &text, &size)) return;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    for (p = (const char *)text; *p;) {
        char line[256], *c, *eq, *t;
        size_t n = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (n + 1 < sizeof(line)) line[n++] = *p;
            p++;
        }
        while (*p == '\n' || *p == '\r') p++;
        line[n] = 0;
        if ((c = strstr(line, "//")) != 0) *c = 0;
        t = str_trim(line);
        if (!*t) continue;
        if ((c = strchr(t, '{')) != 0) {
            /* A block opens: its name is the line before (or the text before the brace). */
            *c = 0;
            if (*str_trim(t)) {
                /* "Race = 50 {": the name and its value on the brace's line. */
                char *q = strchr(t, '=');
                pending_val[0] = 0;
                if (q) {
                    *q = 0;
                    str_copy(pending_val, sizeof(pending_val), str_trim(q + 1));
                }
                str_copy(pending, sizeof(pending), str_trim(t));
            }
            if (depth < 8) str_copy(names[depth], sizeof(names[0]), pending);
            if (depth == 0 && !g_gdb_name[0]) str_copy(g_gdb_name, sizeof(g_gdb_name), pending);
            /* The game takes the first child of a name (spec_circuits 9): only the first Weather block and, in it, the
               first block of each session; a later one is read as no block. */
            if (depth == 1 && strcasecmp(names[1], "Weather") == 0) {
                if (wx_seen) names[1][0] = 0;
                wx_seen = 1;
            }
            if (depth == 2 && strcasecmp(names[1], "Weather") == 0) {
                /* Each session block is kept with its value (the game chooses among the blocks of a name). */
                wx_cur = -1;
                for (i = 0; i < 8; i++) {
                    if (strcasecmp(names[2], k_sessions[i]) != 0 || g_weather_n >= WX_BLOCKS) continue;
                    wx_cur = g_weather_n++;
                    g_weather[wx_cur].session = i;
                    g_weather[wx_cur].value = atoi(pending_val) > 0 ? atoi(pending_val) : 100;
                    g_weather[wx_cur].found = 1;
                    break;
                }
            }
            if (depth == 3 && strcasecmp(names[1], "Weather") == 0 && wx_cur >= 0) {
                /* The braces of a step opened just before. */
                if (g_weather[wx_cur].step_open) g_weather[wx_cur].step_braced = 1;
            }
            depth++;
            pending[0] = 0;
            pending_val[0] = 0;
            continue;
        }
        if (strchr(t, '}')) {
            if (depth == 4 && strcasecmp(names[1], "Weather") == 0 && wx_cur >= 0) {
                /* A step's braces close: the keys after them are the session's again. */
                if (g_weather[wx_cur].step_braced) g_weather[wx_cur].step_open = g_weather[wx_cur].step_braced = 0;
            }
            if (depth == 3 && strcasecmp(names[1], "Weather") == 0) wx_cur = -1;
            if (depth > 0) depth--;
            pending[0] = 0;
            continue;
        }
        if (!(eq = strchr(t, '='))) {
            str_copy(pending, sizeof(pending), t);
            continue;
        }
        *eq = 0;
        if (depth <= 1) {
            gdb_put(str_trim(t), str_trim(eq + 1));
        } else if (depth == 2 && strcasecmp(names[1], "Weather") == 0) {
            /* "Race = 50" then its brace on the next line. */
            str_copy(pending, sizeof(pending), str_trim(t));
            str_copy(pending_val, sizeof(pending_val), str_trim(eq + 1));
        } else if ((depth == 3 || depth == 4) && strcasecmp(names[1], "Weather") == 0 && wx_cur >= 0) {
            weather_key(wx_cur, str_trim(t), str_trim(eq + 1), depth);
        }
    }
    free(text);
    {
        char v[72];
        if (track_gdb_text("RaceLaps", v, sizeof(v))) g_race_laps = atoi(v);
        if (track_gdb_text("RaceTime", v, sizeof(v))) g_race_minutes = (float)atof(v);
        if (track_gdb_text("TrackType", v, sizeof(v))) {
            /* The steward's road-course byte (spec_son 10.7): an oval only for these TrackType values, compared whole
               without case; anything else ("Speedway/Infield Road Course" included) is a road course. */
            static const char *const k_ovals[] = {"superspeedway", "superspeedway oval", "speedway", "speedway oval", "short track",
                                                  "short track oval"};
            size_t o;
            for (o = 0; o < sizeof(k_ovals) / sizeof(k_ovals[0]); o++) {
                if (strcasecmp(str_trim(v), k_ovals[o]) == 0) g_track_oval = 1;
            }
        }
        /* ReversePitOrder: the pits counted from the end of PitGroupOrder whenever the key is there with a value other
           than "False" (case aside), "0" included. */
        if (track_gdb_text("ReversePitOrder", v, sizeof(v))) g_reverse_pits = strcasecmp(v, "False") != 0;
    }
}

/* ---------- terrain (TDF, spec_circuits 3) ---------- */

typedef struct TerVar { char name[32]; float v; } TerVar;

static float ter_value(const char *s, const TerVar *vars, int nv, float fallback) {
    char *end;
    float f = strtof(s, &end);
    int i;
    if (end != s) return f;
    for (i = 0; i < nv; i++) {
        if (strcasecmp(vars[i].name, s) == 0) return vars[i].v;
    }
    return fallback;
}

/* The vehicle sounds of a Sound= name (spec_circuits 3.5): rolling, skid, hit, in the TERRAIN_SOUND_* order. */
static void ter_sound(TrackTerrain *t, int s) {
    static const int k_snd[9][3] = {
        {17, 34, 40}, {18, 35, 40}, {19, 36, 45}, {20, 37, 45}, {21, 38, 45}, {22, 34, 40}, {40, 40, 40}, {40, 40, 40}, {45, 45, 45},
    };
    t->sound = s;
    t->snd_roll = k_snd[s][0];
    t->snd_skid = k_snd[s][1];
    t->snd_hit = k_snd[s][2];
}

int ci_contains(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    if (!n) return 0;
    for (; *hay; hay++) {
        if (strncasecmp(hay, needle, n) == 0) return 1;
    }
    return 0;
}

/* One [FEEDBACK] block (spec_circuits 3.2), its lines joined: the game's defaults, then each key in the order met. Dry
   sets the wet grip's gap to itself (no wet grip without Wet); Wet sets the gap to Dry - Wet. A block that
   IncludeTracks does not name, or that ExcludeTracks names (the GDB head block's name, a substring without case), does
   not exist. */
static void ter_commit(char *block, const TerVar *vars, int nv) {
    static const char *const k_sounds[9] = {"dry", "wet", "grass", "dirt", "gravel", "rumble", "guardrail", "solidwall", "tirewall"};
    static const char *const k_fx[16] = {"dust", "dirt", "whitesmoke", "tiresmoke", "blacksmoke", "flames", "spray", "skid",
                                         "softskid", "wetskid", "groove", "wetgroove", "particle", "spark", "rain", "wallskid"};
    TrackTerrain t;
    char *tok, *save = 0;
    char mats[256] = "", incl[160] = "", excl[160] = "";
    float gap = 0;
    int has_sound = 0, has_coll = 0, has_road = 0;
    if (g_ter_count >= TER_MAX) return;
    memset(&t, 0, sizeof(t));
    t.wear = 1.0f;
    t.fx_block = -1;
    t.bump_len = 0.1f;
    t.top_speed = 1.0f / 104.0f;
    ter_sound(&t, TERRAIN_SOUND_DRY);
    for (tok = strtok_r(block, " \t", &save); tok; tok = strtok_r(0, " \t", &save)) {
        char *eq = strchr(tok, '='), *v;
        if (!eq) continue;
        *eq = 0;
        v = eq + 1;
        if (strcasecmp(tok, "Dry") == 0) {
            t.dry = ter_value(v, vars, nv, 0);
            gap = t.dry;
        } else if (strcasecmp(tok, "Wet") == 0) gap = t.dry - ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "Resistance") == 0) t.resistance = ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "Wear") == 0) t.wear = ter_value(v, vars, nv, 1.0f);
        else if (strcasecmp(tok, "BumpAmp") == 0) t.bump_amp = ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "BumpWavelen") == 0) t.bump_len = fmaxf(ter_value(v, vars, nv, 0), 0.4f);
        else if (strcasecmp(tok, "Spring") == 0) t.spring = ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "Damper") == 0) t.damper = ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "CollFrict") == 0) t.coll_frict = ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "Sparks") == 0) t.sparks = atoi(v) & 255;
        else if (strcasecmp(tok, "Scraping") == 0) t.scraping = atoi(v) & 255;
        else if (strcasecmp(tok, "WallSkids") == 0) t.wall_skids = atoi(v) & 255;
        else if (strcasecmp(tok, "Sink") == 0) t.sink = ter_value(v, vars, nv, 0);
        else if (strcasecmp(tok, "TopSpeed") == 0) t.top_speed = 1.0f / fmaxf(ter_value(v, vars, nv, 104.0f), 1.0f);
        else if (strcasecmp(tok, "Legal") == 0) t.legal = strcasecmp(v, "true") == 0;
        else if (strcasecmp(tok, "FilterID") == 0) {
            int id = atoi(v);
            if (id >= 0 && id <= 254) t.filter_id = id;
        } else if (strcasecmp(tok, "Sound") == 0) {
            int s;
            for (s = 0; s < 9; s++) {
                if (strcasecmp(v, k_sounds[s]) == 0) {
                    ter_sound(&t, s);
                    has_sound = 1;
                }
            }
        } else if (strcasecmp(tok, "InsideColl") == 0 || strcasecmp(tok, "OutsideColl") == 0) {
            str_copy(t.coll_file[tolower((unsigned char)tok[0]) == 'o'], sizeof(t.coll_file[0]), v);
            has_coll = 1;
        } else if (strcasecmp(tok, "InsideRoad") == 0 || strcasecmp(tok, "OutsideRoad") == 0) {
            str_copy(t.road_file[tolower((unsigned char)tok[0]) == 'o'], sizeof(t.road_file[0]), v);
            has_road = 1;
        } else if (strcasecmp(tok, "Reaction") == 0) {
            int f;
            for (f = 0; f < 16; f++) {
                if (strcasecmp(v, k_fx[f]) == 0) t.reactions |= 1u << f;
            }
        } else if (strcasecmp(tok, "Materials") == 0) str_copy(mats, sizeof(mats), v);
        else if (strcasecmp(tok, "IncludeTracks") == 0) str_copy(incl, sizeof(incl), v);
        else if (strcasecmp(tok, "ExcludeTracks") == 0) str_copy(excl, sizeof(excl), v);
    }
    if (!mats[0]) return;
    if (incl[0] && !ci_contains(incl, g_gdb_name)) return;
    if (excl[0] && ci_contains(excl, g_gdb_name)) return;
    t.wet = t.dry - gap;
    /* The block's own files: after its Sound= name, wherever the keys stand on the line, InsideRoad / OutsideRoad make
       its rolling sound 23 and InsideColl / OutsideColl its hit sound 51; the Sound= name keeps the skid (and the
       rolling or the hit the other keys leave). Without a Sound= name, rolling and skids stay dry. */
    if (has_road) t.snd_roll = 23;
    if (has_coll) t.snd_hit = 51;
    if (has_coll && !has_sound) t.sound = TERRAIN_SOUND_OWN_COLL;
    t.hit_sound = has_coll ? TERRAIN_SOUND_OWN_COLL : t.sound;
    g_ter[g_ter_count] = t;
    for (tok = strtok_r(mats, ",", &save); tok && g_ter_match_count < TER_MATCH_MAX; tok = strtok_r(0, ",", &save)) {
        char *m = str_trim(tok);
        if (!*m) continue;
        str_copy(g_ter_match[g_ter_match_count].prefix, sizeof(g_ter_match[0].prefix), m);
        g_ter_match[g_ter_match_count].ter = (uint8_t)g_ter_count;
        g_ter_match_count++;
    }
    g_ter_count++;
}

int track_sound_object(int index, int *type, float pos[3]) {
    if (index < 0 || index >= g_sounder_count) return 0;
    *type = g_sounder[index].type;
    memcpy(pos, g_sounder[index].pos, sizeof(g_sounder[index].pos));
    return 1;
}

const char *track_road_sound(int outside) {
    int i;
    for (i = 0; i < g_ter_count; i++) {
        if (g_ter[i].road_file[outside ? 1 : 0][0]) return g_ter[i].road_file[outside ? 1 : 0];
    }
    return "";
}

const char *track_coll_sound(int outside) {
    int i;
    for (i = 0; i < g_ter_count; i++) {
        if (g_ter[i].coll_file[outside ? 1 : 0][0]) return g_ter[i].coll_file[outside ? 1 : 0];
    }
    return "";
}

/* The [LOOSE] section's SearchPath= and MASFile= (three of each at most, spec_effets 2.5): opened in the scene's
   window while the effects' reserves are made, closed after (none in the installed TDF). */
#define TDF_WINDOW 3
static char g_tdf_dirs[TDF_WINDOW][160], g_tdf_mas[TDF_WINDOW][160];
static int g_tdf_dir_n, g_tdf_mas_n, g_tdf_saved_dirs, g_tdf_saved_mas;

void tdf_window(int on) {
    int i;
    if (on) {
        g_tdf_saved_dirs = g_files.dir_count;
        g_tdf_saved_mas = g_files.mas_count;
        for (i = 0; i < g_tdf_dir_n; i++) mas_search_path(&g_files, g_tdf_dirs[i]);
        for (i = 0; i < g_tdf_mas_n; i++) mas_search_mas(&g_files, g_tdf_mas[i]);
        return;
    }
    for (i = g_tdf_saved_dirs; i < g_files.dir_count; i++) {
        free(g_files.dirs[i].names);
        g_files.dirs[i].names = 0;
    }
    for (i = g_tdf_saved_mas; i < g_files.mas_count; i++) mas_index_free(&g_files.mas[i]);
    if (g_files.dir_count > g_tdf_saved_dirs) g_files.dir_count = g_tdf_saved_dirs;
    if (g_files.mas_count > g_tdf_saved_mas) g_files.mas_count = g_tdf_saved_mas;
}

/* The GDB (a tree) names its TDF (TerrainDataFile, relative to the GDB's folder) and may override its track variables;
   otherwise terrain.tdf. */
void tdf_load(const char *gdb_path) {
    static TerVar vars[160];
    static char block[2048];
    char dir[PATH_CAP], path[PATH_CAP], name[160] = "";
    uint8_t *text = 0;
    size_t size = 0;
    const char *p;
    int nv = 0, n_gdb, in_vars = 0, in_block = 0, in_loose = 0, i, have_rain = 0;
    g_ter_count = g_ter_match_count = 0;
    g_tdf_dir_n = g_tdf_mas_n = 0;
    parent_of(gdb_path, dir, sizeof(dir));
    gdb_load(gdb_path);
    track_gdb_text("TerrainDataFile", name, sizeof(name));
    /* GDB values win over the TDF's track variables. */
    for (i = 0; i < g_gdb_key_count && nv < 160; i++) {
        char *end;
        float f = strtof(g_gdb_keys[i].text, &end);
        if (end == g_gdb_keys[i].text) continue;
        str_copy(vars[nv].name, sizeof(vars[nv].name), g_gdb_keys[i].name);
        vars[nv++].v = f;
    }
    n_gdb = nv;
    if (!(name[0] && walk_find(dir, name, path, sizeof(path))) && !walk_find(dir, "terrain.tdf", path, sizeof(path))) return;
    if (!read_file(path, &text, &size)) return;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    block[0] = 0;
    for (p = (const char *)text;;) {
        char line[512], *c;
        size_t n = 0;
        int end = !*p;
        if (!end) {
            while (*p && *p != '\n' && *p != '\r') { if (n + 1 < sizeof(line)) line[n++] = *p; p++; }
            while (*p == '\n' || *p == '\r') p++;
        }
        line[n] = 0;
        if ((c = strstr(line, "//")) != 0) *c = 0;
        str_trim(line);
        if (end || line[0] == '[') {
            if (in_block) {
                /* The block's reactions go to particles.c (spec_effets 2) when the block exists for this track. */
                static char copy[2048];
                int before = g_ter_count;
                str_copy(copy, sizeof(copy), block);
                ter_commit(block, vars, nv);
                if (g_ter_count > before) {
                    g_ter[before].fx_block = before;
                    particles_declare(copy, before);
                }
            }
            block[0] = 0;
            in_block = !end && strncasecmp(line, "[FEEDBACK]", 10) == 0;
            in_vars = !end && strncasecmp(line, "[TRACKVARS]", 11) == 0;
            in_loose = !end && strncasecmp(line, "[LOOSE]", 7) == 0;
            if (end) break;
            continue;
        }
        if (in_loose) {
            /* The loose effects (spec_effets 2.3): sparks, engine smoke and flames, groove, wall skids, drops, the wet
               band; and up to three SearchPath= and MASFile= for their maps. */
            if (strncasecmp(line, "SearchPath=", 11) == 0) {
                if (g_tdf_dir_n < TDF_WINDOW) str_copy(g_tdf_dirs[g_tdf_dir_n++], sizeof(g_tdf_dirs[0]), str_trim(line + 11));
            } else if (strncasecmp(line, "MASFile=", 8) == 0) {
                if (g_tdf_mas_n < TDF_WINDOW) str_copy(g_tdf_mas[g_tdf_mas_n++], sizeof(g_tdf_mas[0]), str_trim(line + 8));
            } else {
                if (strncasecmp(line, "Reaction=rain", 13) == 0 && (line[13] == ' ' || line[13] == '\t' || !line[13])) have_rain = 1;
                particles_declare(line, -1);
            }
        } else if (in_vars) {
            char *eq = strchr(line, '=');
            int known = 0;
            if (!eq) continue;
            *eq = 0;
            for (i = 0; i < n_gdb; i++) {
                if (strcasecmp(vars[i].name, str_trim(line)) == 0) known = 1;
            }
            if (!known && nv < 160 && strlen(str_trim(line)) < 32) {
                str_copy(vars[nv].name, sizeof(vars[nv].name), str_trim(line));
                vars[nv++].v = strtof(str_trim(eq + 1), 0);
            }
        } else if (in_block && strlen(block) + n + 2 < sizeof(block)) {
            strcat(block, " ");
            strcat(block, line);
        }
    }
    free(text);
    if (!have_rain && port_on(PORT_RAIN_EVERY_TRACK)) {
        /* ~Rain On Every Track (the port's, not the game's): a track whose TDF declares no drops takes the one installed
           line that does, Lienz's (its commented template in every other TDF), the game's law of the drops and its
           common map raindrop.tga (commonmaps.mas); its draws are the port's own (particles_declare_own). */
        particles_declare_own("Reaction=rain Tex=raindrop.tga Max=4096 Scale=(0.5,0.5,0.3) Particle=Plane+Deformable DestBlend=InvSrcAlpha SrcBlend=SrcAlpha");
        glview_log("tdf: no Reaction=rain: Lienz's drops added (~Rain On Every Track)");
    }
}

/* First FEEDBACK whose Materials entry starts the material name, in file order. */
uint8_t terrain_for(const char *material) {
    int i;
    for (i = 0; i < g_ter_match_count; i++) {
        size_t n = strlen(g_ter_match[i].prefix);
        if (n && strncasecmp(material, g_ter_match[i].prefix, n) == 0) return g_ter_match[i].ter;
    }
    return TER_NONE;
}

static void ground_gather(const GmtMesh *mesh, const MeshReq *req) {
    /* Each material's terrain, as many as the mesh has (gmt.h), in a table of its own grown to the largest mesh. */
    static uint8_t *ter;
    static int ter_cap;
    float a[3], b[3], c[3], mv[12];
    int i, k, moved = req_move(req, mesh, mv);
    if (mesh->material_count > ter_cap) {
        uint8_t *t = realloc(ter, (size_t)mesh->material_count);
        if (!t) return;
        ter = t;
        ter_cap = mesh->material_count;
    }
    for (i = 0; i < mesh->material_count; i++) ter[i] = terrain_for(mesh->materials[i].name);
    g_cur_pit = req->pit;
    if (mesh->tris) {
        for (i = 0; i < mesh->tri_count; i++) {
            const GmtTri *t = &mesh->tris[i];
            const GmtPrim *prim = &mesh->prims[t->prim];
            for (k = 0; k < 3; k++) {
                a[k] = prim->verts[(size_t)t->v[0] * 8 + k];
                b[k] = prim->verts[(size_t)t->v[1] * 8 + k];
                c[k] = prim->verts[(size_t)t->v[2] * 8 + k];
            }
            if (moved) move_point(mv, a), move_point(mv, b), move_point(mv, c);
            hat_in_add(a, b, c, prim->material >= 0 && prim->material < mesh->material_count ? ter[prim->material] : TER_NONE);
        }
    } else {
        int j;
        for (i = 0; i < mesh->prim_count; i++) {
            const GmtPrim *prim = &mesh->prims[i];
            for (j = 0; j + 2 < prim->icount; j += 3) {
                for (k = 0; k < 3; k++) {
                    a[k] = prim->verts[(size_t)prim->indices[j] * 8 + k];
                    b[k] = prim->verts[(size_t)prim->indices[j + 1] * 8 + k];
                    c[k] = prim->verts[(size_t)prim->indices[j + 2] * 8 + k];
                }
                if (moved) move_point(mv, a), move_point(mv, b), move_point(mv, c);
                hat_in_add(a, b, c, prim->material >= 0 && prim->material < mesh->material_count ? ter[prim->material] : TER_NONE);
            }
        }
    }
    g_cur_pit = 0;
}

/* A mesh of the ground (spec_sol_hat 2.1: every HATTarget mesh of the scene's instances). A timing trigger's is one too
   (RallyWorld's LaManzana gives its five planes HATTarget=True; the HAT keeps a triangle of them only if its material
   has a terrain block with a Dry and it faces up, as any other). */
static int ground_mesh(const MeshReq *q) {
    return (q->flags & MESH_HAT) && !q->moveable;
}

/* What a track's ground is built from, as one number (the port's cache is good while it is the same): the terrain
   blocks (Dry, Sink, their materials), and each mesh of the ground: its name, its place, its pit object, its file's
   size and first bytes (the header: its counts and offsets), as the scene's lookups find it. */
static uint64_t ground_key(const MeshReq *reqs, int count, int planes) {
    uint64_t h = 14695981039346656037ull;
    uint32_t v[3] = {HAT_VERSION, (uint32_t)sizeof(HatTri), (uint32_t)planes};
    int i;
    h = fnv1a64(h, v, sizeof(v));
    for (i = 0; i < g_ter_count; i++) {
        h = fnv1a64(h, &g_ter[i].dry, sizeof(float));
        h = fnv1a64(h, &g_ter[i].sink, sizeof(float));
    }
    for (i = 0; i < g_ter_match_count; i++) {
        h = fnv1a64(h, g_ter_match[i].prefix, strlen(g_ter_match[i].prefix) + 1);
        h = fnv1a64(h, &g_ter_match[i].ter, sizeof(g_ter_match[i].ter));
    }
    for (i = 0; i < count; i++) {
        uint8_t head[1024];
        size_t got = 0, full = 0;
        uint64_t sz;
        if (!ground_mesh(&reqs[i])) continue;
        h = fnv1a64(h, reqs[i].file, strlen(reqs[i].file) + 1);
        h = fnv1a64(h, reqs[i].pose, sizeof(reqs[i].pose));
        h = fnv1a64(h, &reqs[i].own, 2);
        h = fnv1a64(h, &reqs[i].pit, sizeof(reqs[i].pit));
        if (!mas_search_peek(&g_files, reqs[i].file, head, sizeof(head), &got, &full)) got = full = 0;
        sz = full;
        h = fnv1a64(h, &sz, sizeof(sz));
        h = fnv1a64(h, head, got);
    }
    return h;
}

/* A cache's writer on an open file (ctx: its handle), for hat_write and water_write: 1 when every byte was written. */
int fd_io_write(void *ctx, void *buf, size_t bytes) {
    return plat_write(*(int *)ctx, buf, bytes) == (int)bytes;
}

/* Its reader, for hat_read and water_read: 1 when every byte was read. */
int fd_io_read(void *ctx, void *buf, size_t bytes) {
    /* The console reads a large block in one call or not at all: in pieces. */
    uint8_t *p = buf;
    while (bytes) {
        size_t n = bytes > (1u << 20) ? (1u << 20) : bytes;
        if (plat_read(*(int *)ctx, p, n) != (int)n) return 0;
        p += n;
        bytes -= n;
    }
    return 1;
}

void ground_cache_path(const char *scn, char *out, size_t cap, const char *ext) {
    const char *base = scn, *q;
    char name[80];
    size_t n = 0;
    for (q = scn; *q; q++) {
        if (*q == '/' || *q == '\\') base = q + 1;
    }
    for (q = base; *q && *q != '.' && n + 1 < sizeof(name); q++) name[n++] = *q;
    name[n] = 0;
    snprintf(out, cap, "%s/ground/%s.%s", plat_cache_dir(), name, ext);
}

/* The number the last ground was built from (ground_key): part of the water map's (water_key). */
uint64_t g_ground_key;

/* The ground of a track built once is kept on the card (the game keeps its own in UserData/LOG/HAT, rebuilt when the
   scene or the TDF is newer): <cache>/ground/<scene>.hat, with the number its sources gave (ground_key). */
static int ground_cache_read(const char *scn, uint64_t key) {
    char path[PATH_CAP];
    uint64_t head[2] = {0, 0};
    int fd, ok;
    ground_cache_path(scn, path, sizeof(path), "hat");
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    ok = plat_read(fd, head, sizeof(head)) == (int)sizeof(head) && head[0] == 0x3154414846525ull && head[1] == key &&
         hat_read(&g_hat, fd_io_read, &fd, hat_alloc);
    plat_close(fd);
    return ok;
}

static void ground_cache_write(const char *scn, uint64_t key) {
    char path[PATH_CAP], tmp[PATH_CAP], dir[PATH_CAP];
    uint64_t head[2] = {0x3154414846525ull, key};
    int fd, ok;
    snprintf(dir, sizeof(dir), "%s/ground", plat_cache_dir());
    plat_mkdir(plat_cache_dir());
    plat_mkdir(dir);
    ground_cache_path(scn, path, sizeof(path), "hat");
    ground_cache_path(scn, tmp, sizeof(tmp), "tmp");
    fd = plat_open(tmp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd < 0) return;
    ok = plat_write(fd, head, sizeof(head)) == (int)sizeof(head) && hat_write(&g_hat, fd_io_write, &fd);
    plat_close(fd);
    if (ok) {
        plat_remove(path);
        ok = plat_rename(tmp, path) == 0;
    }
    if (!ok) plat_remove(tmp);
}

/* The game's ground (hat.h), before the scene's meshes are loaded (the heap is at its emptiest): from the port's cache
   when the track's sources are the ones it was built from, else built from the triangles of the HATTarget meshes (their
   files are read here for their triangles alone, and again by the load) and kept. ~Ground Planes (port.h): 0 the game's
   ground; 1 the scene's triangles as planes; 2 the game's ground, and the planes when the memory to build it is short
   (the console), instead of the load failing. Always Rebuild HAT (PLR): the game builds its ground again at every load
   of a track without reading its file, then writes the file again; the port does the same with its cache. */
void ground_load(const char *scn, const MeshReq *reqs, int count, GmtMesh *mesh) {
    float dry[TER_MAX + 1], sink[TER_MAX + 1];
    HatCheck *chk = 0;
    uint64_t t0 = prof_now(), key;
    char line[400];
    int choice = (int)(port_value(PORT_GROUND_PLANES) + 0.5f), planes = choice == 1, i, ok, cached = 0, fell = 0, threads = 1;
    int rebuild = settings_value("Always Rebuild HAT", 0.0f) != 0.0f;
    for (i = 0; i < g_ter_count; i++) {
        dry[i] = g_ter[i].dry;
        sink[i] = g_ter[i].sink;
    }
    key = ground_key(reqs, count, planes);
    g_ground_key = key;
    if (!g_hat_dump && !rebuild && ground_cache_read(scn, key)) {
        cached = ok = 1;
    } else {
        for (i = 0; i < count; i++) {
            uint8_t *data = 0;
            size_t bytes = 0;
            int got;
            if (!ground_mesh(&reqs[i])) continue;
            mem_need(1);
            gmt_need_geometry(1);
            got = pull(reqs[i].file, &data, &bytes);
            mem_need(0);
            if (got && req_mesh_parse(&reqs[i], data, bytes, mesh, 0)) {
                ground_gather(mesh, &reqs[i]);
                gmt_free(mesh);
            }
            free(data);
            gmt_need_geometry(0);
        }
        /* the smoothing and the overlaps on the cores (port, ~Ground Build Workers: the same ground to the byte) */
        Jobs *jobs = jobs_create_for_load("rfv_ground", (int)port_value(PORT_GROUND_BUILD_WORKERS));
        threads = 1 + (jobs ? jobs_workers(jobs) : 0);
        ok = hat_build(&g_hat, g_hat_in, g_hat_in_n, dry, sink, g_ter_count, planes, g_hat_dump ? &chk : 0, hat_alloc, jobs);
        if (!ok && choice == 2) {
            fell = 1;
            ok = hat_build(&g_hat, g_hat_in, g_hat_in_n, dry, sink, g_ter_count, 1, 0, hat_alloc, jobs);
        }
        jobs_free(jobs);
        if (ok && !fell && !g_hat_dump) ground_cache_write(scn, key);
    }
    if (!ok) g_cc.grids_failed++;
    snprintf(line, sizeof(line),
             "track ground: %s%d triangles of the scene, %d kept (%d cuts of sides over 150 m), pieces left in 4 / 2 / 1: %d / %d / %d, "
             "%d without area, %d triangles (%d flagged, %d planes), %u KiB at most while building, %u KiB kept, %.1f ms "
             "(%d thread(s))%s%s%s",
             cached ? "from the cache, " : "", g_hat.in_count, g_hat.used, g_hat.cut, g_hat.kept4, g_hat.kept2, g_hat.kept1,
             g_hat.removed + g_hat.failed, g_hat.count, g_hat.flagged, g_hat.planes, g_hat.peak_kib,
             (unsigned)(hat_bytes(&g_hat) / 1024u),
             (double)(prof_now() - t0) / 1000.0, threads, ok ? "" : " (no memory: no ground)",
             fell ? " (no memory for the game's ground: the scene's triangles as planes)" : planes ? " (~Ground Planes: the scene's triangles as planes)" : "",
             rebuild ? " (Always Rebuild HAT)" : "");
    glview_log(line);
    if (fell) g_cc.ground_planes = 1;
    if (ok && chk) hat_dump(chk, dry, sink);
    hat_check_free(chk);
    free(g_hat_in);
    g_hat_in = 0;
    g_hat_in_n = g_hat_in_cap = 0;
}
