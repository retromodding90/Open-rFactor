/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The career: its deals and money, its lists (the cars owned, the season's states and cars, the statistics), its
   gains and totals (spec_carriere 2, 3), the championship's weekend (spec_championnat 2 to 5) and its test words. */

#include "apps.h"

#include "ai.h"
#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "lang.h"
#include "movie.h"
#include "profile.h"
#include "race.h"
#include "rfm.h"
#include "scalar.h"
#include "season.h"
#include "settings.h"

#include <ctype.h>
#include <math.h>
#include <string.h>
#include <strings.h>

const VehicleDeal *deal_for(const CatalogItem *car) {
    int i;
    for (i = 0; car && i < g_deal_count; i++) {
        if (g_deals[i].path == car->path) {
            return &g_deals[i];
        }
    }
    return 0;
}

int owned_test(void *ctx, const CatalogItem *car) {
    (void)ctx;
    return career_owned(&g_career, car->path) != 0;
}

void money_text(int value, char *out, size_t cap) {
    char digits[24];
    char tmp[32];
    int len, i, j = 0;
    snprintf(digits, sizeof(digits), "%d", value < 0 ? -value : value);
    len = (int)strlen(digits);
    if (value < 0) {
        tmp[j++] = '-';
    }
    for (i = 0; i < len && j + 2 < (int)sizeof(tmp); i++) {
        if (i > 0 && (len - i) % 3 == 0) {
            tmp[j++] = ',';
        }
        tmp[j++] = digits[i];
    }
    tmp[j] = 0;
    str_copy(out, cap, tmp);
}

/* ---- lists made from the career (made again when g_career_gen changes, never each frame) ---- */

/* The catalogue item of each owned vehicle of the career ([VEHICLE] File=, relative to the game folder), 0 when the
   vehicle is not installed. The career's list has no bound: these lists grow with it and never shrink (an index of
   the last update stays inside them). */
const CatalogItem **g_owned_item;
static int g_owned_cap;
static unsigned g_owned_gen;

/* Room for n entries in a list of the owned vehicles (grown, never shrunk). */
static void *owned_room(void *list, int *cap, int n, size_t size) {
    if (n <= *cap) return list;
    while (*cap < n) *cap = *cap ? *cap * 2 : 64;
    return xrealloc(list, (size_t)*cap * size);
}

static void owned_items_update(void) {
    int v, i;
    if (g_owned_gen == g_career_gen) return;
    g_owned_gen = g_career_gen;
    g_owned_item = owned_room(g_owned_item, &g_owned_cap, g_career.vehicle_count, sizeof(*g_owned_item));
    for (v = 0; v < g_career.vehicle_count; v++) {
        char path[PATH_CAP];
        const char *base = g_career.vehicles[v].file, *s;
        size_t stem_n;
        g_owned_item[v] = 0;
        career_full_path(&g_career, g_career.vehicles[v].file, path, sizeof(path));
        /* The file's name first (the catalogue's stem, a quick no), then the whole path. */
        for (s = base; *s; s++) {
            if (*s == '/' || *s == '\\') base = s + 1;
        }
        stem_n = strlen(base);
        if (stem_n > 4 && strcasecmp(base + stem_n - 4, ".veh") == 0) stem_n -= 4;
        for (i = 0; g_cat && i < g_cat->vehicle_count && !g_owned_item[v]; i++) {
            const CatalogItem *c = &g_cat->vehicles[i];
            if (strncasecmp(c->stem, base, stem_n) || c->stem[stem_n]) continue;
            if (strcasecmp(c->path, path) == 0) g_owned_item[v] = c;
        }
    }
}

/* An owned vehicle that a season's Vehicle Filter takes (M): the season's list of vehicles. */
static int season_takes(const RfmSeason *s, const CatalogItem *car) {
    return car && rfm_filter_match(s->vehicle_filter[0] ? s->vehicle_filter : "*", car->classes);
}

/* One state per season of the current rFm: a list as long as its seasons (grown, never shrunk). */
static unsigned char *g_season_state;
static int g_season_state_count, g_season_state_cap;
static unsigned g_season_state_gen;
static int g_season_state_rfm = -2;

void season_states_update(void) {
    const Rfm *rfm = current_rfm();
    int i, v;
    if (g_season_state_gen == g_career_gen && g_season_state_rfm == g_rfm) return;
    g_season_state_gen = g_career_gen;
    g_season_state_rfm = g_rfm;
    owned_items_update();
    g_season_state_count = 0;
    if (!rfm || !LIST_ROOM(g_season_state, g_season_state_cap, rfm->season_count)) return;
    g_season_state_count = rfm->season_count;
    for (i = 0; i < rfm->season_count; i++) {
        const RfmSeason *s = &rfm->seasons[i];
        int fits = 0;
        for (v = 0; v < g_career.vehicle_count && !fits; v++) fits = season_takes(s, g_owned_item[v]);
        if (career_season_index(&g_career, s->name, 2) >= 0) g_season_state[i] = SEASON_IN_PROGRESS;
        else if (g_career.experience < s->min_experience) g_season_state[i] = SEASON_LOCKED;
        else if (g_career.money < s->entry_fee) g_season_state[i] = SEASON_FUNDS;
        else if (fits) g_season_state[i] = SEASON_AVAILABLE;
        else g_season_state[i] = SEASON_NEED;
    }
}

int season_state(int i) {
    return i >= 0 && i < g_season_state_count ? g_season_state[i] : SEASON_LOCKED;
}

int season_pickable(int i) {
    const Rfm *rfm = current_rfm();
    if (!rfm || i < 0 || i >= rfm->season_count) return 0;
    season_states_update();
    return season_state(i) == SEASON_IN_PROGRESS || season_state(i) == SEASON_AVAILABLE;
}

/* CAREER_VEHICLE_SELECT: the owned vehicles the picked season takes. */
int *g_season_car_index; /* career vehicle index (grown with the career's list, never shrunk) */
int g_season_car_count, g_season_car_cap;
static unsigned g_season_car_gen;
static int g_season_car_season = -2;

void season_vehicles_update(void) {
    const Rfm *rfm = current_rfm();
    int v;
    if (g_season_car_gen == g_career_gen && g_season_car_season == g_season) return;
    g_season_car_gen = g_career_gen;
    g_season_car_season = g_season;
    g_season_car_count = 0;
    owned_items_update();
    if (!rfm || g_season < 0 || g_season >= rfm->season_count) return;
    g_season_car_index = owned_room(g_season_car_index, &g_season_car_cap, g_career.vehicle_count,
        sizeof(*g_season_car_index));
    for (v = 0; v < g_career.vehicle_count; v++) {
        if (season_takes(&rfm->seasons[g_season], g_owned_item[v])) g_season_car_index[g_season_car_count++] = v;
    }
}

/* The vehicle of the season list that CONTINUE keeps: the one selected in the menu when the list has it, else the
   first. -1 when the list is empty. */
int season_vehicle_pick(void) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    int k;
    season_vehicles_update();
    for (k = 0; k < g_season_car_count; k++) {
        if (g_owned_item[g_season_car_index[k]] == car) return k;
    }
    return g_season_car_count > 0 ? 0 : -1;
}

/* Entering CAREER_VEHICLE_SELECT: the season's vehicle shown, the menu's car when the list has it, else the first. */
void season_vehicle_show(void) {
    int k = season_vehicle_pick();
    if (k >= 0 && content_selected_vehicle(g_cat) != g_owned_item[g_season_car_index[k]] &&
        content_select_vehicle(g_cat, g_owned_item[g_season_car_index[k]]->path)) {
        open_ancestors(g_cat->row_pick);
        remember_vehicle();
    }
}

/* A vehicle record's description (the record's +504; spec_carriere 4.3): the VEH's Description, without one "#" +
   Number (4 characters at most) + a space + Team (50 at most). The vehicle list and the profile's vehicle box show it
   (the opponents' draw sorts by it). */
void veh_description(const CatalogItem *car, char *out, size_t cap) {
    const char *d = content_field(car, "Description");
    if (d[0]) str_copy(out, cap, d);
    else snprintf(out, cap, "#%.4s %.50s", content_field(car, "Number"), content_field(car, "Team"));
}

/* BASICPROFILEPAGE's statistics: for each track of the career's [PLAYERTRACKSTAT], "Circuit: <name>", a header with the
   first column empty, a row per ClassRecord ("* OVERALL *" for "*"; laps with thousands separators; times m:ss.sss,
   "-:--.---" when none), an empty row between tracks. Rows tab separated, '\n' between rows. */
static char *g_stats;
static size_t g_stats_len, g_stats_cap;
static unsigned g_stats_gen;

static void stats_add(const char *row) {
    size_t n = strlen(row);
    if (g_stats_len + n + 2 > g_stats_cap) {
        g_stats_cap = (g_stats_len + n + 2) * 2;
        g_stats = xrealloc(g_stats, g_stats_cap);
    }
    memcpy(g_stats + g_stats_len, row, n);
    g_stats_len += n;
    g_stats[g_stats_len++] = '\n';
    g_stats[g_stats_len] = 0;
}

static void lap_time_text(float t, char *out, size_t cap) {
    if (t <= 0.0f) {
        str_copy(out, cap, "-:--.---");
    } else {
        int m = (int)(t / 60.0f);
        snprintf(out, cap, "%d:%06.3f", m, t - (float)m * 60.0f);
    }
}

static void stats_cb(void *ctx, const char *track, const CareerClassRecord *rec) {
    char row[256], laps[24], best[16], qual[16], race[16];
    int *tracks = ctx;
    if (!rec) {
        const char *shown = track;
        int i;
        if ((*tracks)++ > 0) stats_add("");
        /* The track's name as the page shows it (through the rFm's tracks): the SettingsFolder of the mod's GDB block
           of that name (without case), else its TrackName, else the career's name as written. Real game: BRIANZA_JR
           shows "Brianza_JR", JACKSONVILLE500 "Jacksonville". M: the block is found by the GDB's file name (the
           installed GDBs' blocks are named after their files). */
        for (i = 0; g_cat && i < g_cat->visible_track_count; i++) {
            const CatalogItem *t = &g_cat->tracks[g_cat->visible_tracks[i]];
            if (strcasecmp(t->stem, track) == 0) {
                const char *f = content_field(t, "SettingsFolder");
                shown = f[0] ? f : content_field(t, "TrackName")[0] ? content_field(t, "TrackName") : track;
                break;
            }
        }
        /* "Circuit:" and each heading through the dictionary. */
        snprintf(row, sizeof(row), "%s %s", lang_tr("Circuit:"), shown);
        stats_add(row);
        snprintf(row, sizeof(row), "\t-%s-\t-%s-\t-%s-\t-%s-\t-%s-", lang_tr("Class"), lang_tr("Laps"), lang_tr("Best"), lang_tr("Qualifying"),
                 lang_tr("Race"));
        stats_add(row);
        return;
    }
    money_text(rec->laps, laps, sizeof(laps));
    lap_time_text(rec->best, best, sizeof(best));
    lap_time_text(rec->qual, qual, sizeof(qual));
    lap_time_text(rec->race, race, sizeof(race));
    snprintf(row, sizeof(row), "\t%s\t%s\t%s\t%s\t%s", strcmp(rec->cls, "*") == 0 ? lang_tr("* OVERALL *") : rec->cls, laps, best, qual, race);
    stats_add(row);
}

const char *stats_text(void) {
    if (g_stats_gen != g_career_gen || !g_stats) {
        int tracks = 0;
        g_stats_gen = g_career_gen;
        g_stats_len = 0;
        stats_add("");
        g_stats_len = 0;
        g_stats[0] = 0;
        career_track_stats(&g_career, stats_cb, &tracks);
    }
    return g_stats;
}

/* The career's credits (the steward's disqualifications and fines name 2 % of them, spec_penalites 2.4) and the
   game's way of writing an amount (thousands separated by commas). */
int apps_career_money(void) {
    return g_career.money;
}

/* The steward's debit of a fine or a disqualification (called at once by the fine and the disqualification): Money +=
   round(-FineMoneyMult x X), saturated; the credits it took (before less after). */
int apps_career_debit(float x) {
    int before = g_career.money;
    career_add_money(&g_career, career_round(-g_career.mult[2 * CAREER_PAY_FINE + 1] * x));
    g_career_gen++;
    return before - g_career.money;
}

/* The season of the rules' lookups (spec_seances 2): the one the menus set for the lookups (lookups_set: the
   championship's current season, none outside it, as the game's menus set or clear it), "" without one. */
const char *apps_season_name(void) {
    const CareerSeason *cs = g_game_mode == GAME_MODE_CHAMPIONSHIP ? career_current_season(&g_career) : 0;
    return cs ? cs->name : "";
}

void apps_money_text(int value, char *out, size_t cap) {
    money_text(value, out, cap);
}

/* ---- the career's gains and totals (spec_carriere 2, 3) ---- */

/* The mode's pair: 2 and 3 "Single", 4 "Career", 5 "Multi", else none (-1). which: 0 pole, 1 win, 2 points. */
static int pay_pair(int which) {
    int g = g_game_mode == GAME_MODE_QUICKRACE || g_game_mode == GAME_MODE_GRANDPRIX ? 0 : g_game_mode == GAME_MODE_CHAMPIONSHIP ? 1
          : g_game_mode == GAME_MODE_MULTIPLAYER ? 2 : -1;
    if (g < 0) return -1;
    return (which == 0 ? CAREER_PAY_POLE_SINGLE : which == 1 ? CAREER_PAY_WIN_SINGLE : CAREER_PAY_POINTS_SINGLE) + g;
}

static void pay(int pair, float v) {
    if (pair >= 0 && g_career.path[0]) career_pay(&g_career, pair, v);
}

/* A car's strength: a = AI Driver Strength (CURNT) / 100, f = 1 + (a - 1) / (1 - 70 x 0.005) with the option's minimum
   70; x the cube of q, its maximum power over mass (+14332, read at the moment of the reward) over the player's car's
   (q = 1 without a player's value); at most 1.5 unless the car took the flag. */
static float car_force(const SeasonCar *c, float player_power) {
    float a = settings_value("AI Driver Strength", 95.0f) * 0.01f;
    float f = 1.0f + (a - 1.0f) / (1.0f - 70.0f * 0.005f), q = player_power > 0 ? c->power / player_power : 1.0f;
    f *= q * q * q;
    if (c->status != 1 && f > 1.5f) f = 1.5f;
    return f;
}

/* The player's car among the session's cars, -1 without. */
static int player_car(const SeasonCar *cars, const int *ai_of, int n) {
    int c;
    for (c = 0; c < n; c++) {
        if (ai_of[c] < 0 && cars[c].place > 0) return c;
    }
    return -1;
}

/* The race's gain: r the player's share of the driving; S = 0.01 + the strengths of the cars placed behind him, C = 0.1
   + their number; the win W = r S x 128 (first) or x 32, then the points P = pts S r 192 / C. */
static void race_gain(const SeasonCar *cars, int n, int me, float r, float *W, float *P) {
    float S = 0.01f, C;
    int c, behind = 0;
    for (c = 0; c < n; c++) {
        if (c != me && cars[c].place > cars[me].place) {
            S += car_force(&cars[c], cars[me].power);
            behind++;
        }
    }
    C = 0.1f + (float)behind;
    *W = r * S * (cars[me].place == 1 ? 128.0f : 32.0f);
    *P = season_points(cars, n, me, 7, 0) * S * r * 192.0f / C;
}

/* Test log: each car's maximum power over mass (+14332, W/kg) and strength, in the order of the slots. */
static void log_powers(const SeasonCar *cars, int n, int me) {
    char line[600];
    size_t at;
    int c;
    at = (size_t)snprintf(line, sizeof(line), "career: power/mass and strength by slot:");
    for (c = 0; c < n && at < sizeof(line) - 24; c++)
        at += (size_t)snprintf(line + at, sizeof(line) - at, " P%d %.1f %.3f%s", cars[c].place, cars[c].power, car_force(&cars[c], cars[me].power),
                               c == me ? "*" : "");
    apps_log(line);
}

static void reward_race(void) {
    SeasonCar cars[GAME_SLOTS];
    int ai_of[GAME_SLOTS], n = race_season_cars(cars, ai_of, GAME_SLOTS), me = player_car(cars, ai_of, n);
    float r = race_drive_share(), W, P;
    if (me >= 0) log_powers(cars, n, me);
    if (me < 0 || r < 0) return;
    lookups_set();
    race_gain(cars, n, me, r, &W, &P);
    pay(pay_pair(1), W);
    pay(pay_pair(2), P);
    {
        char line[200];
        snprintf(line, sizeof(line), "career: race gain, place %d of %d, r %.3f, W %.2f, P %.2f -> experience %d, credits %d", cars[me].place, n, r, W,
                 P, g_career.experience, g_career.money);
        apps_log(line);
    }
}

/* The qualifying's gain: S the strengths behind, Fq + 1 / field for each of them with a time; the pole V = S r x 32,
   else S Fq r x 8. */
static float qual_gain(const SeasonCar *cars, int n, int me, float r) {
    float S = 0, Fq = 0;
    int c;
    for (c = 0; c < n; c++) {
        if (c == me || cars[c].place <= cars[me].place) continue;
        S += car_force(&cars[c], cars[me].power);
        if (cars[c].best > 0) Fq += 1.0f / (float)n;
    }
    return cars[me].place == 1 ? S * r * 32.0f : S * Fq * r * 8.0f;
}

static void reward_qual(void) {
    SeasonCar cars[GAME_SLOTS];
    int ai_of[GAME_SLOTS], n = race_season_cars(cars, ai_of, GAME_SLOTS), me = player_car(cars, ai_of, n);
    float r = race_drive_share();
    if (me < 0 || r < 0 || n <= 0) return;
    pay(pay_pair(0), qual_gain(cars, n, me, r));
    {
        char line[160];
        snprintf(line, sizeof(line), "career: qualifying gain, place %d of %d, r %.3f, V %.2f -> experience %d, credits %d", cars[me].place, n, r,
                 qual_gain(cars, n, me, r), g_career.experience, g_career.money);
        apps_log(line);
    }
}

/* Test only ("gaintest"): the worked examples of spec_carriere 2.12 (10 cars of one model, r = 1, scoring 10-8-6-5-4-3-2-1
   of the series' lookup, multipliers 1) computed by the code above, rounded as the game does. */
void apps_test_gains(void (*log)(const char *line)) {
    SeasonCar cars[10];
    char line[300];
    float W, P;
    int c, me;
    lookups_set();
    memset(cars, 0, sizeof(cars));
    for (c = 0; c < 10; c++) {
        cars[c].place = c + 1;
        cars[c].laps = 10;
        cars[c].status = 1;
        cars[c].best = 90.0f + (float)c;
        str_copy(cars[c].cls, sizeof(cars[c].cls), "A");
    }
    for (me = 2; me >= 0; me -= 2) {
        race_gain(cars, 10, me, 1.0f, &W, &P);
        snprintf(line, sizeof(line), "gaintest: race place %d strength %.3f: W %.2f -> %d, P %.2f -> %d; qualifying %.2f -> %d", me + 1,
                 car_force(&cars[0], cars[me].power), W, career_round(W), P, career_round(P), qual_gain(cars, 10, me, 1.0f), career_round(qual_gain(cars, 10, me, 1.0f)));
        log(line);
    }
    snprintf(line, sizeof(line), "gaintest: season of 6 races, alone before 9 of strength 1: %d; lap of 90 s: %d; round(12.5) %d round(13.5) %d",
             career_round(sqrtf(6.0f) * 9.0f * 512.0f), career_round(0.15f * 90.0f), career_round(12.5f), career_round(13.5f));
    log(line);
}

/* The season's reward, when its last race is carried: the opponents with fewer points add their strength, as many half
   of it (a tie), more: no title; V = sqrt(races) S x 512 (alone), 256 (tied) or 128, Champ multipliers. */
static void reward_season(const CareerSeason *cs, int races) {
    SeasonCar cars[GAME_SLOTS];
    int ai_of[GAME_SLOTS], n = race_season_cars(cars, ai_of, GAME_SLOTS), e, c, beaten = 0, tie = 0, me = player_car(cars, ai_of, n);
    float P = cs->entry[SEASON_PLAYER].points, S = 0;
    if (me < 0) return;
    for (e = 0; e < SEASON_PLAYER; e++) {
        const SeasonEntry *en = &cs->entry[e];
        float f = 1.0f;
        if (!en->active) continue;
        for (c = 0; c < n; c++) {
            if (ai_of[c] >= 0 && ai_slot(ai_of[c]) - 1 == en->orig_grid) f = car_force(&cars[c], cars[me].power);
        }
        if (en->points > P) beaten = 1;
        else if (en->points == P) {
            S += f * 0.5f;
            if (!beaten) tie = 1;
        } else {
            S += f;
        }
    }
    pay(CAREER_PAY_CHAMP, sqrtf((float)races) * S * (beaten ? 128.0f : tie ? 256.0f : 512.0f));
}

/* A race begins (Steward::Restart): TotalRaces, AvgStartPosition, with opponents TotalRacesWithAI and
   AvgOpponentStrength, AvgRaceDistance (100 x Race Length), a pole of modes 3 and 4. */
void career_race_start(int kind, int grid) {
    Career *c = &g_career;
    int n, k;
    float x;
    if (kind != 7 || !c->path[0]) return;
    n = ++c->total_races;
    if (n == 1) c->avg_start = (float)grid;
    else if (n >= 2) c->avg_start = clampf(((float)(n - 1) * c->avg_start + (float)grid) / (float)n, 1.0f, 104.0f);
    if (settings_value("Opponents", 0) > 0) {
        k = c->total_races_ai;
        c->total_races_ai = k + 1 == 0 ? 1 : k + 1;
        c->avg_opp = clampf(((float)k * c->avg_opp + settings_value("AI Driver Strength", 95.0f)) / (float)(k + 1), 70.0f, 120.0f);
    }
    x = 100.0f * settings_value("Race Length", 0.1f);
    if (n >= 2) c->avg_dist = ((float)(n - 1) * c->avg_dist + x) / (float)n;
    else if (n == 1) c->avg_dist = c->avg_dist + x;
    else c->avg_dist = x / (float)n;
    c->avg_dist = clampf(c->avg_dist, 1.0f, 200.0f);
    if ((g_game_mode == GAME_MODE_GRANDPRIX || g_game_mode == GAME_MODE_CHAMPIONSHIP) && grid == 1) c->total_poles++;
}

/* A race arrives: AvgFinishPosition, TotalWins, TotalPointsScored in modes 3 and 4. */
static void career_race_end(void) {
    SeasonCar cars[GAME_SLOTS];
    int ai_of[GAME_SLOTS], n, me, p, races;
    Career *c = &g_career;
    if (!c->path[0] || race_session_kind() != 7) return;
    n = race_season_cars(cars, ai_of, GAME_SLOTS);
    me = player_car(cars, ai_of, n);
    if (me < 0) return;
    p = cars[me].place;
    races = c->total_races;
    if (races >= 2) c->avg_finish = ((float)(races - 1) * c->avg_finish + (float)p) / (float)races;
    else if (races == 1) c->avg_finish = c->avg_finish + (float)p;
    else c->avg_finish = 104.0f;
    c->avg_finish = clampf(c->avg_finish, 1.0f, 104.0f);
    if (p == 1) c->total_wins++;
    lookups_set();
    if (g_game_mode == GAME_MODE_GRANDPRIX || g_game_mode == GAME_MODE_CHAMPIONSHIP) c->total_points += season_points(cars, n, me, 7, 0);
}

/* A session closes: the track's records and TotalLaps; then the gains of the player's timed laps (0.15 x the AIW's lap
   time each) and the debits of his disqualifications (2 % of the credits, at least of 5 000). */
void career_session_close(int kind, int laps, float best) {
    const CatalogItem *trk = content_selected_track(g_cat), *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
    char file[PATH_CAP], name[96], *p;
    int n;
    if (!g_career.path[0] || race_replay_mode_on()) return;
    file[0] = 0;
    name[0] = 0;
    if (trk) {
        /* The track's list keeps its names in capitals, as the vehicles' (TracksDir + the path found, _strupr): the
           player's files have BRIANZA_JR, GAMEDATA\LOCATIONS\BRIANZA\BRIANZA_JR\BRIANZA_JR. */
        career_relative_file(&g_career, trk->path, file, sizeof(file));
        p = strrchr(file, '.');
        if (p) *p = 0;
        str_copy(name, sizeof(name), trk->stem);
        for (p = file; *p; p++) *p = (char)toupper((unsigned char)*p);
        for (p = name; *p; p++) *p = (char)toupper((unsigned char)*p);
    }
    if (owned) refresh_upgrades();
    career_track_session(&g_career, name, file, owned ? upgrades_class(&g_upgrades, owned, car->category) : "", laps, best, kind);
    {
        /* Each timed lap: 0.15 x the AIW's reference lap time of its crossing (+0x1B8), when positive. */
        float T[32];
        int count[32], g, ng = race_take_timed_laps(T, count, 32);
        for (g = 0; g < ng; g++) {
            char line[160];
            for (n = count[g]; n > 0 && T[g] > 0; n--) career_pay(&g_career, CAREER_PAY_LAP, 0.15f * T[g]);
            snprintf(line, sizeof(line), "career: %d timed laps, reference lap %.3f s -> experience %d, credits %d", count[g], T[g],
                     g_career.experience, g_career.money);
            apps_log(line);
        }
    }
    g_career_gen++;
}

/* Restart Race: the race left is paid when half done (spec_carriere 2.11). */
void career_restart(void) {
    if (race_session_kind() == 7 && race_mid_session()) reward_race();
}

/* Leaving a weekend outside the championship (DynMan::Post, Steward::Post): the session's gain when half done
   (qualifying or race), the race's arrival, then the files saved. */
static void career_weekend_leave(void) {
    int kind = race_session_kind();
    if (!g_career.path[0] || race_replay_mode_on() || g_game_mode == GAME_MODE_CHAMPIONSHIP) return;
    if (race_mid_session()) {
        if (kind == 5) reward_qual();
        else if (kind == 7) reward_race();
    }
    if (kind == 7) career_race_end();
}

/* The multipliers of the career loaded: the lookup with the player file's Season (spec_carriere 1.4). */
static const char *career_key(const char *name) {
    return season_key(name);
}

void career_load_mults(const char *season_name) {
    const Rfm *rfm = current_rfm();
    season_lookup_set(rfm ? rfm->path : "", apps_track_path(), season_name);
    career_set_mults(&g_career, career_key);
}

/* ---- the championship's weekend (spec_championnat 2 to 5) ---- */

/* The Team of a season entry's VEH (+0x78), "" when the VEH is not found. */
static const char *veh_team_cb(const char *veh_file, void *ctx) {
    int i = catalog_of_cch(veh_file);
    (void)ctx;
    return i >= 0 ? content_field(&g_cat->vehicles[i], "Team") : "";
}

/* The visible track (SeasonRaces: the GDBs the rFm's Track Filter takes) of an event's name, without case. */
static int track_of_event(const char *event) {
    int i;
    if (!g_cat || !event || !event[0]) return -1;
    for (i = 0; i < g_cat->visible_track_count; i++) {
        if (strcasecmp(g_cat->tracks[g_cat->visible_tracks[i]].stem, event) == 0) return i;
    }
    return -1;
}

/* Prepare the current race: SceneOrder's line CurrentRace becomes the menu's circuit (an event not found: the game's
   log line, then the first line found), the season's vehicle the player's, every active entry its control. Called by
   NEXT RACE, LOAD CIRCUIT and after a race not the last. 0 when no race is chosen. */
int season_prepare(void) {
    CareerSeason *cs = career_current_season_rw(&g_career);
    int count, race, found, r, i;
    if (!cs || !g_cat) return 0;
    lookups_set();
    count = season_race_count();
    race = cs->current_race;
    if (race < 0 || race >= count) return 0;
    found = track_of_event(season_race_event(race));
    if (found < 0) {
        char line[200];
        snprintf(line, sizeof(line), "Could not find %s as referenced in RFM/season file", season_race_event(race));
        apps_log(line);
        for (r = 0; r < count && found < 0; r++) found = track_of_event(season_race_event(r));
        if (found < 0) return 0;
    }
    g_cat->track_pick = found;
    g_scroll[LIST_DESC_TRACK] = 0;
    open_track_ancestors();
    plr_scene(content_selected_track(g_cat));
    /* The player drives the season's vehicle; the entries their controls. */
    i = catalog_of_cch(cs->entry[SEASON_PLAYER].veh_file);
    if (i >= 0) content_select_vehicle(g_cat, g_cat->vehicles[i].path);
    cs->entry[SEASON_PLAYER].control = 0;
    for (r = 0; r < SEASON_PLAYER; r++) {
        if (cs->entry[r].active) cs->entry[r].control = 1;
    }
    lookups_set();
    return 1;
}

int apps_champ_first_session(void) {
    const CareerSeason *cs = g_game_mode == GAME_MODE_CHAMPIONSHIP ? career_current_season(&g_career) : 0;
    return cs ? (cs->race_session >= 1 && cs->race_session <= 7 ? cs->race_session : 1) : 0;
}

/* The championship's grid (grid = CurrentGridPosition + 1): slot 0 the player, 1 + d the entry d. */
int apps_champ_grid(int *grid_of_slot, int cap) {
    const CareerSeason *cs = g_game_mode == GAME_MODE_CHAMPIONSHIP ? career_current_season(&g_career) : 0;
    int a, d;
    if (!cs || cap < 1) return 0;
    a = career_season_opponents(cs);
    grid_of_slot[0] = cs->entry[SEASON_PLAYER].cur_grid;
    for (d = 0; d < a && 1 + d < cap; d++) grid_of_slot[1 + d] = cs->entry[d].cur_grid;
    return 1 + d;
}

/* Starting Pos 105, "Selected Season" (spec_reglages E.1), for a weekend whose field was just drawn: each car's key is
   the rank (from 1) of its driver's name (the player's name of the PLR, an entry's driver) among the children of the
   Qualifying section of the event's GDB block, without case; 104 when not there or without the section. A selection
   sort with swaps (for each place, the first strictly smaller key after it), then the places 1..N in that order:
   grid_of_slot[slot] = the 0-based place (slot 0 the player, 1 + d the entry d). Returns the cars. The sort: for each
   place, every later car with a strictly smaller key is swapped into it (not stable for equal keys). The list's times
   (the grid times, 10 s or more) are not kept: the port has no grid time. */
int apps_season_grid(int *grid_of_slot, int cap) {
    int n = 1 + (g_field_on ? g_field_n : 0), sec, i, j, c, order[GAME_SLOTS], key[GAME_SLOTS];
    if (n > cap) n = cap;
    if (n > GAME_SLOTS) n = GAME_SLOTS;
    lookups_set();
    sec = season_gdb_section("Qualifying");
    for (i = 0; i < n; i++) {
        const char *name = i == 0 ? (g_player_name[0] ? g_player_name : "Player") : g_field_name[i - 1], *child;
        order[i] = i;
        key[i] = 104;
        for (c = 0; sec >= 0 && (child = season_child_name(sec, c))[0]; c++) {
            if (strcasecmp(child, name) == 0) {
                key[i] = c + 1;
                break;
            }
        }
    }
    for (i = 0; i < n; i++) {
        for (j = i + 1; j < n; j++) {
            if (key[order[j]] < key[order[i]]) {
                int t = order[i];
                order[i] = order[j];
                order[j] = t;
            }
        }
    }
    for (i = 0; i < n; i++) grid_of_slot[order[i]] = i;
    return n;
}

/* What the session carries to the season: the cars in their slots' order, each entry's car (the AI car of slot 1 + d is
   the entry d). */
static int champ_carry(CareerSeason *cs, int kind) {
    SeasonCar cars[GAME_SLOTS];
    int ai_of[GAME_SLOTS], car_of_entry[SEASON_ENTRIES], n, c, e;
    n = race_season_cars(cars, ai_of, GAME_SLOTS);
    for (e = 0; e < SEASON_ENTRIES; e++) car_of_entry[e] = -1;
    for (c = 0; c < n; c++) {
        if (ai_of[c] < 0) {
            car_of_entry[SEASON_PLAYER] = c;
        } else {
            int d = ai_slot(ai_of[c]) - 1;
            if (d >= 0 && d < SEASON_PLAYER) car_of_entry[d] = c;
        }
    }
    lookups_set();
    if (!season_carry(cs, kind, cars, n, car_of_entry)) return 0;
    /* The last race carried: the season's reward. */
    if (cs->race_session == 7 && cs->current_race + 1 >= season_race_count()) reward_season(cs, season_race_count());
    return 1;
}

static int champ_carry_race(CareerSeason *cs, void *ctx) {
    (void)ctx;
    return champ_carry(cs, 7);
}

/* Next Session in a championship: leaving the qualifying with the session's mark carries it (pole, grid); then
   RaceSession goes on by one for each session skipped and one for the move, from its own value (Restart Weekend does
   not touch it, spec_championnat 13 No. 11). */
void champ_next_session(int from, int to) {
    CareerSeason *cs = g_game_mode == GAME_MODE_CHAMPIONSHIP ? career_current_season_rw(&g_career) : 0;
    int k, races, mid = from == 5 && to == 6 && race_mid_session();
    /* The qualifying's gain, in every mode, then in a championship the season. */
    if (mid && !race_replay_mode_on()) reward_qual();
    if (!cs) return;
    lookups_set();
    races = season_race_count();
    if (mid) champ_carry(cs, 5);
    for (k = from; k < to; k++) season_advance(cs, races, champ_carry_race, 0);
    g_career_gen++;
}

/* Leaving a session of the championship: in the race, a car still running has the race simulated, the race carried
   (with the mark, then always by the advance), winRace, the next race (CurrentRace + 1, status 3 after the last), the
   title (TotalChampionships, windrivers), winconstructors, the next track and its video; then, whatever the session,
   the player file and the career are saved. */
void apps_champ_leave(void) {
    CareerSeason *cs = career_current_season_rw(&g_career);
    if (!race_active()) return;
    if (!race_replay_mode_on()) {
        /* MetersDriven (DynMan::Post): the weekend's distance of the player's car, held to [0 ; 20 000 000], added to
           the owned vehicle of its VEH (an unsigned sum). */
        const CatalogItem *car = content_selected_vehicle(g_cat);
        OwnedVehicle *ov = car ? career_owned(&g_career, car->path) : 0;
        float d = race_weekend_distance();
        if (ov) {
            unsigned m = (unsigned)ov->meters_driven + (unsigned)career_round(d < 0 ? 0 : d > 20000000.0f ? 20000000.0f : d);
            ov->meters_driven = (int)m;
        }
    }
    if (g_game_mode != GAME_MODE_CHAMPIONSHIP) {
        career_weekend_leave();
        return;
    }
    if (cs && race_session_kind() == 7) {
        SeasonCar cars[GAME_SLOTS];
        int ai_of[GAME_SLOTS], n, c, won = 0, races, ended, drivers_first = 0, constructors_first = 0;
        race_leave_simulate();
        lookups_set();
        races = season_race_count();
        if (race_mid_session()) {
            reward_race();
            champ_carry(cs, 7);
        }
        n = race_season_cars(cars, ai_of, GAME_SLOTS);
        for (c = 0; c < n; c++) {
            if (ai_of[c] < 0) won = cars[c].place == 1;
        }
        {
            /* The test log: each car's place, laps, status and points. */
            char line[1600];
            size_t ln = (size_t)snprintf(line, sizeof(line), "championship race:");
            for (c = 0; c < n && ln < sizeof(line); c++) {
                ln += (size_t)snprintf(line + ln, sizeof(line) - ln, " [%s p%d l%d s%d %.0f]", ai_of[c] < 0 ? "player" : "ai", cars[c].place, cars[c].laps,
                                       cars[c].status, season_points(cars, n, c, 7, 0));
            }
            apps_log(line);
        }
        season_advance(cs, races, champ_carry_race, 0);
        career_race_end();
        ended = cs->status == 3;
        if (ended && cs->entry[SEASON_PLAYER].points_pos == 0) {
            g_career.total_champ++;
            drivers_first = 1;
        }
        if (ended) {
            const char *mine = veh_team_cb(cs->entry[SEASON_PLAYER].veh_file, 0);
            constructors_first = season_constructor_position(cs, mine, veh_team_cb, 0) == 1;
        }
        movie_championship_race(won, ended, drivers_first, constructors_first);
        if (!ended && season_prepare()) movie_championship_track(apps_track_path());
    }
    if (g_player_name[0]) profile_save();
    if (g_career.path[0]) career_save(&g_career);
    g_career_gen++;
}

/* The drivers' standings of CAREER_PAGE_ONE and CAREER NEXT RACE STANDINGS (59 and 68), made when the page opens
   (method +0x5C, spec_championnat 13 No. 1). */
char (*g_stand_rows)[200];
int g_stand_n;

void standings_make(void) {
    const CareerSeason *cs = career_current_season(&g_career);
    g_stand_n = 0;
    if (!cs) return;
    g_stand_rows = xrealloc(g_stand_rows, (size_t)SEASON_ENTRIES * sizeof(*g_stand_rows));
    g_stand_n = season_standings(cs, veh_team_cb, 0, g_stand_rows, SEASON_ENTRIES);
}

/* CAREER_PAGE_ONE's season status. */
void season_status_text(char *out, size_t cap) {
    lookups_set();
    season_status(career_current_season(&g_career), out, cap);
}

/* Test only ("champtest"): the rFm season of that name picked in the season list, with the first owned vehicle it
   takes (CONTINUE's). 0 when there is none or it cannot be picked. */
int apps_test_season(const char *name) {
    const Rfm *rfm = current_rfm();
    int i, k;
    for (i = 0; rfm && i < rfm->season_count; i++) {
        if (strcasecmp(rfm->seasons[i].name, name) != 0 || !season_pickable(i)) continue;
        g_season = i;
        season_vehicles_update();
        k = season_vehicle_pick();
        g_season_vehicle = k >= 0 ? g_career.vehicles[g_season_car_index[k]].id : -1;
        return k >= 0;
    }
    return 0;
}

/* Test only: the current season in a line (status, race, session, the player's entry, the money, SEASONSTATUS, the
   standings' first rows). */
void apps_champ_test_line(char *out, size_t cap) {
    const CareerSeason *cs = career_current_season(&g_career);
    char status[64], pts[32];
    size_t n;
    int r;
    if (!cs) {
        snprintf(out, cap, " | no season, money %d", g_career.money);
        return;
    }
    season_status_text(status, sizeof(status));
    career_number(cs->entry[SEASON_PLAYER].points, 0, pts, sizeof(pts));
    n = (size_t)snprintf(out, cap, " | season \"%s\" st %d race %d sess %d over %d opp %d | status \"%s\" | player pts %s pos %d poles %d grid %d/%d | money %d | rows",
                         cs->name, cs->status, cs->current_race, cs->race_session, cs->race_over, career_season_opponents(cs), status, pts,
                         cs->entry[SEASON_PLAYER].points_pos, cs->entry[SEASON_PLAYER].poles, cs->entry[SEASON_PLAYER].orig_grid,
                         cs->entry[SEASON_PLAYER].cur_grid, g_career.money);
    standings_make();
    for (r = 0; r < g_stand_n && r < 4 && n < cap; r++) n += (size_t)snprintf(out + n, cap - n, " [%s]", g_stand_rows[r]);
}

/* The game closed: the profile's general save writes the career (spec_championnat 7). */
void apps_exit_save(void) {
    save_career();
}

/* Test only ("cchsave"): the career written again now. */
void apps_test_career_save(void) {
    save_career();
}

int apps_season_current(void) {
    return g_career.cur_season >= 0 && g_career.cur_season < g_career.season_count;
}
