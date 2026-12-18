/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The weekend's field: the opponents' classes and pools (spec_menus_avant_piste 6.3), the draw of the field and the
   drivers' talents (spec_carriere 4), the multiplayer's entries, the AI cars' accessors. */

#include "apps.h"

#include "ai.h"
#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "fsutil.h"
#include "garage.h"
#include "modfs.h"
#include "net.h"
#include "opponents.h"
#include "plat.h"
#include "port.h"
#include "profile.h"
#include "race.h"
#include "rfm.h"
#include "season.h"
#include "settings.h"
#include "sound.h"

#include <string.h>
#include <strings.h>

static void classes_build(void);

char (*g_opp_name)[48];
unsigned char g_opp_on[OPP_CLASSES];
int g_opp_count;
int g_opp_filter_pick;
int g_opp_list_pick;
int g_pool_valid;
static unsigned g_pool_gen;
static int g_pool_mode = -1;
static char g_pool_filter[sizeof(g_sp_filter)];

static int opp_flag(const char *token) {
    return !token[0] || strcasecmp(token, "AI_ONLY") == 0 || strcasecmp(token, "NO_AI") == 0 || strcasecmp(token, "*") == 0;
}

static void opp_add_class(const char *token) {
    int i;
    if (opp_flag(token) || strlen(token) >= 48 || g_opp_count >= OPP_CLASSES) {
        return;
    }
    for (i = 0; i < g_opp_count; i++) {
        if (strcasecmp(g_opp_name[i], token) == 0) {
            return;
        }
    }
    str_copy(g_opp_name[g_opp_count], sizeof(g_opp_name[0]), token);
    g_opp_on[g_opp_count] = 0;
    g_opp_count++;
}

static void opp_each_token(const char *classes, void (*fn)(const char *token, void *ctx), void *ctx) {
    char buf[256];
    char *p;
    str_copy(buf, sizeof(buf), classes ? classes : "");
    for (p = buf; *p;) {
        char *start;
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == '|') p++;
        if (!*p) break;
        start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != ',' && *p != '|') p++;
        if (*p) *p++ = 0;
        fn(start, ctx);
    }
}

static void add_class_cb(const char *token, void *ctx) {
    (void)ctx;
    opp_add_class(token);
}

/* A class among the words of a filter, without case, whatever the filter's length. */
static int class_listed(const char *classes, const char *token) {
    static const char separators[] = " \t,|&!";
    const char *p = classes ? classes : "";
    size_t token_len = strlen(token);
    while (*p) {
        size_t n;
        p += strspn(p, separators);
        n = strcspn(p, separators);
        if (n && n == token_len && strncasecmp(p, token, n) == 0) return 1;
        p += n;
    }
    return 0;
}

/* A vehicle the current rFm admits: one its scan accepted (under VehiclesDir, its Vehicle Filter, its references found,
   spec_shared 1.1.6), AI_ONLY cars included. */
static int rfm_admits(const CatalogItem *car) {
    return content_vehicle_accepted(car);
}

/* The class table of the rFm, made when the rFm changes (open_mod). */
static void classes_build(void) {
    int i;
    if (!g_opp_name) g_opp_name = xmalloc(OPP_CLASSES * sizeof(*g_opp_name));
    g_opp_count = 0;
    g_opp_filter_pick = 0;
    g_opp_list_pick = 0;
    g_pool_valid = 0;
    for (i = 0; g_cat && i < g_cat->vehicle_count; i++) {
        if (rfm_admits(&g_cat->vehicles[i])) opp_each_token(g_cat->vehicles[i].classes, add_class_cb, 0);
    }
}

/* Every class of the table, as Select All writes the filter. */
void classes_all(char *out, size_t cap) {
    size_t n = 0;
    int i;
    out[0] = 0;
    for (i = 0; i < g_opp_count && n + strlen(g_opp_name[i]) + 2 < cap; i++) {
        n += (size_t)snprintf(out + n, cap - n, "|%s", g_opp_name[i]);
    }
}

/* The single player modes' opponents' filter, the player file's PRACT, QUICK and GPRIX Allowed Vehicles (and CURNT, the
   mode in use's), apart from the career's SinglePlayerFilter: the game copies the career's into those three at each
   loading of the mod (career_filters_loaded), and GPRIX's back into the career at each save of it; the OPPONENT
   INFORMATION ticks and Auto-change Opponent List change those keys (g_sp_filter). The port copies them into the
   career only at the loading: a change made in the menus is not kept by the career (not followed). */

/* The ticks from the opponents' filter. */
void classes_ticks(void) {
    int i;
    for (i = 0; i < g_opp_count; i++) g_opp_on[i] = (unsigned char)class_listed(g_sp_filter, g_opp_name[i]);
}

void ensure_classes(void) {
    if (g_classes_rfm == g_rfm) return;
    g_classes_rfm = g_rfm;
    classes_build();
    classes_ticks();
}

/* The player file mirrors the opponents' filter in its "Allowed Vehicles" keys (CURNT, PRACT, QUICK, GPRIX), and the
   multiplayer one in MULTI's: the game saves them with its player object (M: read from the files of the player, where
   they match the careers' filters). */
void filter_to_plr(void) {
    static const char *const keys[] = {"CURNT Allowed Vehicles", "PRACT Allowed Vehicles", "QUICK Allowed Vehicles", "GPRIX Allowed Vehicles"};
    size_t i;
    if (!g_player_name[0] || !g_career.path[0]) return;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if (profile_has_key(keys[i])) profile_set_text(0, keys[i], g_sp_filter);
    }
    profile_save();
}

/* The ticks became the opponents' filter (CURNT, then PRACT, QUICK and GPRIX when the page is left): the player file's
   keys, not the career's filter. */
void classes_to_filter(void) {
    size_t n = 0;
    int i;
    g_sp_filter[0] = 0;
    for (i = 0; i < g_opp_count && n + strlen(g_opp_name[i]) + 2 < sizeof(g_sp_filter); i++) {
        if (g_opp_on[i]) n += (size_t)snprintf(g_sp_filter + n, sizeof(g_sp_filter) - n, "|%s", g_opp_name[i]);
    }
    g_pool_valid = 0;
    filter_to_plr();
}

/* The vehicles of the rFm a filter takes (mode 4: no unlock test, AI_ONLY and NO_AI cars kept). */
static int filter_count(const char *filter) {
    int i, n = 0;
    for (i = 0; g_cat && i < g_cat->vehicle_count; i++) {
        if (rfm_admits(&g_cat->vehicles[i]) && rfm_filter_match(filter, g_cat->vehicles[i].classes)) n++;
    }
    return n;
}

/* After a career's loading, as the game: a filter of the career that is not empty becomes the player file's (the
   single player one its PRACT, QUICK and GPRIX Allowed Vehicles, the port's one g_sp_filter for them; the multiplayer
   one its MULTI Allowed Vehicles), an empty one leaves the player file's as it is; then each of the seven modes'
   filters that takes no vehicle of the rFm (filter_count; an empty filter takes none) becomes every class
   (classes_all). The game's next save of the career copies GPRIX's and MULTI's into its two filters: the career takes
   them now. */
void career_filters_loaded(void) {
    static const char *const k_others[] = {"MULTI Allowed Vehicles", "CHAMP Allowed Vehicles",
                                           "RPLAY Allowed Vehicles"};
    char every[sizeof(g_sp_filter)], value[sizeof(g_sp_filter)];
    size_t i;
    ensure_classes();
    classes_all(every, sizeof(every));
    if (g_career.sp_filter[0]) str_copy(g_sp_filter, sizeof(g_sp_filter), g_career.sp_filter);
    else if (!profile_get("PRACT Allowed Vehicles", g_sp_filter, sizeof(g_sp_filter))) g_sp_filter[0] = 0;
    if (filter_count(g_sp_filter) <= 0) str_copy(g_sp_filter, sizeof(g_sp_filter), every);
    str_copy(g_career.sp_filter, sizeof(g_career.sp_filter), g_sp_filter);
    for (i = 0; i < sizeof(k_others) / sizeof(k_others[0]); i++) {
        int multi = i == 0;
        if (multi && g_career.mp_filter[0]) str_copy(value, sizeof(value), g_career.mp_filter);
        else if (!profile_get(k_others[i], value, sizeof(value))) value[0] = 0;
        if (filter_count(value) <= 0) str_copy(value, sizeof(value), every);
        if (profile_has_key(k_others[i])) profile_set_text(0, k_others[i], value);
        if (multi) str_copy(g_career.mp_filter, sizeof(g_career.mp_filter), value);
    }
}

/* Auto-change Opponent List (player file, 1 by default), when the player picks a vehicle in the vehicle tree or the
   vehicle file list, and with a new career's first starting vehicle: the opponents' filter of the single-player modes
   becomes the class the vehicle's installed upgrades score (upgrades_score_class; every type at level 0 for a car not
   owned) when that class takes a vehicle of the rFm; else the class among the VEH's Classes (split at spaces, commas,
   tabs) that takes a number of the rFm's vehicles nearest to 4 (the first on ties; none taking a vehicle: no change).
   The game writes it into PRACT, QUICK and GPRIX Allowed Vehicles; the port's working filter is the career's
   SinglePlayerFilter, which the player file mirrors (filter_to_plr). */
void auto_opponents(void) {
    const CatalogItem *car = g_cat ? content_selected_vehicle(g_cat) : 0;
    char pick[256] = "", classes[256], *tok, line[400];
    int best = 0x7FFFFFFF;
    if (!car || !g_player_name[0] || !g_career.path[0] || settings_value("Auto-change Opponent List",
        1.0f) == 0.0f) return;
    refresh_upgrades();
    str_copy(pick, sizeof(pick), upgrades_score_class(&g_upgrades, career_owned(&g_career, car->path)));
    if (!pick[0] || filter_count(pick) <= 0) {
        pick[0] = 0;
        str_copy(classes, sizeof(classes), car->classes);
        for (tok = strtok(classes, " ,\t\n"); tok; tok = strtok(0, " ,\t\n")) {
            int i, n = 0;
            for (i = 0; g_cat && i < g_cat->vehicle_count; i++) {
                if (rfm_admits(&g_cat->vehicles[i]) && rfm_filter_match(tok, g_cat->vehicles[i].classes)) n++;
            }
            if (n > 0 && abs(n - 4) < abs(best - 4)) {
                best = n;
                str_copy(pick, sizeof(pick), tok);
            }
        }
        if (!pick[0] || filter_count(pick) <= 0) return;
    }
    snprintf(line, sizeof(line), "career: Auto-change Opponent List: %s -> \"%s\"", car->stem, pick);
    apps_log(line);
    if (strcmp(g_sp_filter, pick) == 0) return;
    str_copy(g_sp_filter, sizeof(g_sp_filter), pick);
    g_pool_valid = 0;
    if (g_classes_rfm == g_rfm) classes_ticks();
    filter_to_plr();
}

/* The rFm season of the championship being raced: the career's current season (by name), else the season picked. */
static int champ_rfm_season(void) {
    const Rfm *rfm = current_rfm();
    const CareerSeason *cs = career_current_season(&g_career);
    int i;
    for (i = 0; cs && rfm && i < rfm->season_count; i++) {
        if (strcasecmp(rfm->seasons[i].name, cs->name) == 0) return i;
    }
    return rfm && g_season >= 0 && g_season < rfm->season_count ? g_season : -1;
}

/* The possible opponents (mode 1): the vehicles of the rFm whose Classes pass SinglePlayerFilter with "!NO_AI", without
   the unlock test. A championship draws from its season's Vehicle Filter. */
static int car_in_pool(const CatalogItem *car, const char *filter) {
    return rfm_admits(car) && rfm_filter_match(filter, car->classes);
}

/* The opponents' pool, in catalogue order. Made again only when the filter, the career or the mode changes (a series
   can hold thousands of cars). */
int *g_pool;
int g_pool_count, g_pool_cap;
/* Test word (main.c "seq=", item "filter=CLASSES"): the opponents' filter for the run, in place of the career's, which
   is neither changed nor saved. */
static char g_test_filter[128];

/* The monitor's DRIVE (APP_BUTTON_TOREALTIME), also the test word "redrive=T"'s press: leaving to drive, the car is
   prepared from the garage's setup through tempGarage.svm (spec_garage_moniteur 7.1), then the main loop puts the
   player in it (race_start_drive). */
void apps_test_drive(void) {
    if (race_active() && !race_driving()) garage_prepare_car();
    g_request = APPS_REQ_DRIVE;
}

void apps_test_filter(const char *classes) {
    str_copy(g_test_filter, sizeof(g_test_filter), classes ? classes : "");
    g_pool_valid = 0;
}

/* The Vehicle Filter of a championship's season (spec_championnat 1.3, 13 No. 10): its block's, else the rFm's root's,
   else CHAMP Allowed Vehicles, a space and the root's (empty then). CHAMP's is read whole from the player file (every
   class of a big rFm, career_filters_loaded, is longer than a setting's text). */
void season_vehicle_filter(const RfmSeason *rs, char *out, size_t cap) {
    const Rfm *rfm = current_rfm();
    char champ[sizeof(g_sp_filter)];
    if (rs && rs->vehicle_filter[0]) str_copy(out, cap, rs->vehicle_filter);
    else if (rfm && rfm->vehicle_filter[0]) str_copy(out, cap, rfm->vehicle_filter);
    else {
        if (!profile_get("CHAMP Allowed Vehicles", champ, sizeof(champ))) {
            str_copy(champ, sizeof(champ), settings_string("CHAMP Allowed Vehicles", ""));
        }
        snprintf(out, cap, "%s ", champ);
    }
}

void pool_make(const char *classes, int champ) {
    char filter[sizeof(g_pool_filter) + 8];
    int i;
    if (g_pool_valid && g_pool_gen == g_career_gen && g_pool_mode == champ && strcmp(g_pool_filter, classes) == 0) return;
    if (!g_cat) return;
    if (g_pool_cap < g_cat->vehicle_count + 1) {
        g_pool_cap = g_cat->vehicle_count + 1;
        g_pool = xrealloc(g_pool, (size_t)g_pool_cap * sizeof(int));
    }
    snprintf(filter, sizeof(filter), "%s !NO_AI", classes);
    g_pool_count = 0;
    for (i = 0; i < g_cat->vehicle_count; i++) {
        if (car_in_pool(&g_cat->vehicles[i], filter)) g_pool[g_pool_count++] = i;
    }
    str_copy(g_pool_filter, sizeof(g_pool_filter), classes);
    g_pool_valid = 1;
    g_pool_gen = g_career_gen;
    g_pool_mode = champ;
}

static int g_no_player; /* below: the kiosk's session, the dedicated server */

void pool_fill(void) {
    char classes[sizeof(g_sp_filter)];
    int champ = g_game_mode == GAME_MODE_CHAMPIONSHIP;
    if (champ) {
        const Rfm *rfm = current_rfm();
        int s = champ_rfm_season();
        season_vehicle_filter(rfm && s >= 0 ? &rfm->seasons[s] : 0, classes, sizeof(classes));
    } else if (g_game_mode == GAME_MODE_MULTIPLAYER && g_no_player && !g_test_filter[0] &&
               (g_career.mp_filter[0] || profile_get("MULTI Allowed Vehicles", classes, sizeof(classes)))) {
        /* The dedicated server: its multiplayer filter (the career's MultiPlayerFilter, else the player file's MULTI
           Allowed Vehicles), the vehicles its window's "Available Opponents" lists (spec_multijoueur 7.2). */
        if (g_career.mp_filter[0]) str_copy(classes, sizeof(classes), g_career.mp_filter);
    } else {
        str_copy(classes, sizeof(classes), g_test_filter[0] ? g_test_filter : g_sp_filter);
    }
    pool_make(classes, champ);
}

/* The opponents' filter of the mode (the results' VehiclesAllowed): the championship season's Vehicle Filter, else the
   career's SinglePlayerFilter. */
const char *apps_opponent_filter(void) {
    const Rfm *rfm = current_rfm();
    if (g_game_mode == GAME_MODE_CHAMPIONSHIP) {
        int s = champ_rfm_season();
        if (s >= 0 && rfm->seasons[s].vehicle_filter[0]) return rfm->seasons[s].vehicle_filter;
        if (rfm && rfm->vehicle_filter[0]) return rfm->vehicle_filter;
    }
    return g_sp_filter;
}

/* Multi Filter add all / remove all / invert all (codes 29 to 31). */
void apps_ai_filter(int mode) {
    int i;
    ensure_classes();
    for (i = 0; i < g_opp_count; i++) {
        if (mode == 1) g_opp_on[i] = 1;
        else if (mode == 2) g_opp_on[i] = (unsigned char)!g_opp_on[i];
        else g_opp_on[i] = 0;
    }
    classes_to_filter();
}

/* ---- the field of the weekend (the game's slots 1..): the draw (spec_carriere 4) at each weekend of Test Day, Quick
   Race and Grand Prix, one more at each Add AI; a championship's active entries 0..A-1 with their drivers
   (spec_championnat 2.2). g_field[d]: the catalogue index of entry d, -1 for a season's VEH not found. ---- */
static int *g_field;
int g_field_n, g_field_cap, g_field_on;
char (*g_field_name)[128];
/* The multiplayer's field (net.c, apps_net_field): the session's other cars come from the server, none drawn; each entry's
   upgrade code as its machine sent it (spec_multijoueur 9.4). */
static int g_net_field;
static unsigned char (*g_field_code)[9];
static int g_field_champ;

static void field_room(int n) {
    int was = g_field_cap;
    if (n <= g_field_cap) return;
    g_field_cap = n + 8;
    g_field = xrealloc(g_field, (size_t)g_field_cap * sizeof(int));
    g_field_name = xrealloc(g_field_name, (size_t)g_field_cap * sizeof(*g_field_name));
    g_field_code = xrealloc(g_field_code, (size_t)g_field_cap * sizeof(*g_field_code));
    memset(g_field_code + was, 0, (size_t)(g_field_cap - was) * sizeof(*g_field_code));
}

static const char *const k_talent_info[TALENT_INFO] = {"Nationality", "DateofBirth", "Starts", "Poles", "Wins", "DriversChampionships"};
static TalentQ *g_talent;
int g_talent_n, g_talent_cap, g_talent_read;

static void talents_read(void) {
    char rel[128], dir[PATH_CAP], *names = 0, *p;
    int count, k;
    if (g_talent_read) return;
    g_talent_read = 1;
    rfm_config_value(g_game_root, "DriversDir", "GAMEDATA\\TALENT\\", rel, sizeof(rel));
    for (p = rel; *p; p++) {
        if (*p == '\\') *p = '/';
    }
    k = (int)strlen(rel);
    while (k > 0 && rel[k - 1] == '/') rel[--k] = 0;
    if (!resolve_from(g_game_root, rel, dir, sizeof(dir))) return;
    count = dir_list(dir, &names);
    for (k = 0, p = names; k < count && p; k++, p += strlen(p) + 1) {
        size_t n = strlen(p);
        char path[PATH_CAP], name[64] = "";
        uint8_t *data = 0;
        size_t size = 0;
        char *t, *line;
        int depth = 0;
        if (n < 5 || strcasecmp(p + n - 4, ".rcd") != 0) continue;
        snprintf(path, sizeof(path), "%s/%s", dir, p);
        if (!read_file(path, &data, &size) || !data) continue;
        t = xmalloc(size + 1);
        memcpy(t, data, size);
        t[size] = 0;
        free(data);
        for (line = t; line && *line;) {
            char *nl = strchr(line, '\n'), *c, *tr;
            if (nl) *nl = 0;
            c = strstr(line, "//");
            if (c) *c = 0;
            tr = str_trim(line);
            if (tr[0] == '{') {
                depth++;
            } else if (tr[0] == '}') {
                if (depth > 0) depth--;
            } else if (tr[0] && depth == 0) {
                /* A driver's block: its entry. */
                str_copy(name, sizeof(name), tr);
                if (g_talent_n >= g_talent_cap) {
                    g_talent_cap = g_talent_cap ? g_talent_cap * 2 : 64;
                    g_talent = xrealloc(g_talent, (size_t)g_talent_cap * sizeof(TalentQ));
                }
                memset(&g_talent[g_talent_n], 0, sizeof(TalentQ));
                str_copy(g_talent[g_talent_n++].name, sizeof(g_talent[0].name), name);
            } else if (depth == 1 && g_talent_n > 0 && name[0] && (c = strchr(tr, '='))) {
                TalentQ *e = &g_talent[g_talent_n - 1];
                char key[48];
                size_t kn = (size_t)(c - tr), ki;
                if (kn >= sizeof(key)) kn = sizeof(key) - 1;
                memcpy(key, tr, kn);
                key[kn] = 0;
                str_trim(key);
                if (strcasecmp(key, "QualifyingAbility") == 0) {
                    e->q = (float)atof(c + 1);
                    e->has_q = 1;
                }
                for (ki = 0; ki < TALENT_INFO; ki++) {
                    if (strcasecmp(key, k_talent_info[ki]) == 0) {
                        char *v = str_trim(c + 1);
                        str_copy(e->info[ki], sizeof(e->info[ki]), v);
                        e->has_info |= (unsigned char)(1u << ki);
                    }
                }
            }
            line = nl ? nl + 1 : 0;
        }
        free(t);
    }
    free(names);
}

static int talent_q(const char *driver, float *q, void *ctx) {
    int i;
    (void)ctx;
    talents_read();
    for (i = 0; i < g_talent_n; i++) {
        if (g_talent[i].has_q && strcasecmp(g_talent[i].name, driver) == 0) {
            *q = g_talent[i].q;
            return 1;
        }
    }
    return 0;
}

/* The talent block of that driver (the first of that name), 0 without one. */
const TalentQ *talent_block(const char *driver) {
    int i;
    if (!driver || !driver[0]) return 0;
    talents_read();
    for (i = 0; i < g_talent_n; i++) {
        if (strcasecmp(g_talent[i].name, driver) == 0) return &g_talent[i];
    }
    return 0;
}

int apps_driver_nationality(const char *driver, char *out, size_t cap) {
    const TalentQ *t = talent_block(driver);
    out[0] = 0;
    if (!t || !(t->has_info & 1)) return 0;
    str_copy(out, cap, t->info[0]);
    return 1;
}

/* The driver of a VEH: Driver1, else Driver. */
const char *veh_driver(const CatalogItem *car) {
    const char *d = content_field(car, "Driver1");
    return d[0] ? d : content_field(car, "Driver");
}

/* Max Vehicles Per Class of the event's GDB: each child "class = most". */
static int draw_caps(OppCap *caps, int cap) {
    int sec = season_gdb_section("Max Vehicles Per Class"), n = 0;
    const char *name;
    if (sec < 0) return 0;
    while (n < cap && (name = season_child_name(sec, n))[0]) {
        str_copy(caps[n].cls, sizeof(caps[n].cls), name);
        caps[n].most = atoi(season_child_value(sec, n));
        n++;
    }
    return n;
}

/* The lookups of the championship and the career: the rFm, the selected track's GDB, the season (the championship's in
   mode 4, else none: the root). */
void lookups_set(void) {
    const Rfm *rfm = current_rfm();
    const CareerSeason *cs = g_game_mode == GAME_MODE_CHAMPIONSHIP ? career_current_season(&g_career) : 0;
    season_lookup_set(rfm ? rfm->path : "", apps_track_path(), cs ? cs->name : "");
}

/* The game's draw of n opponents among the pool of the filter (its candidates in the base's order), the vehicles
   taken given; out: catalogue indices in the final order. Returns the count (0 without a candidate: the game's log
   line). */
int draw_from_pool(int n, const char *const *taken, int nt, int *out) {
    OppCandidate *c;
    char (*desc)[64];
    int *pick, i, got;
    OppCap caps[16];
    if (!g_cat || n <= 0) return 0;
    if (g_pool_count == 0) {
        apps_log("No vehicles exist that satisfy filter passed to GenerateOpponents");
        return 0;
    }
    c = xmalloc((size_t)g_pool_count * sizeof(*c));
    desc = xmalloc((size_t)g_pool_count * sizeof(*desc));
    pick = xmalloc((size_t)n * sizeof(int));
    for (i = 0; i < g_pool_count; i++) {
        const CatalogItem *car = &g_cat->vehicles[g_pool[i]];
        const char *d = content_field(car, "Description");
        if (!d[0]) {
            /* "#" Number (4 characters at most), a space, Team (50 at most). */
            snprintf(desc[i], sizeof(desc[i]), "#%.4s %.50s", content_field(car, "Number"), content_field(car, "Team"));
            d = desc[i];
        }
        c[i].item = g_pool[i];
        c[i].path = car->path;
        c[i].classes = car->classes;
        c[i].description = d;
        c[i].driver = veh_driver(car);
    }
    lookups_set();
    got = opponents_draw(c, g_pool_count, n, taken, nt, apps_vehicle_path(), caps, draw_caps(caps, 16), talent_q, 0, pick);
    for (i = 0; i < got; i++) out[i] = c[pick[i]].item;
    free(c);
    free(desc);
    free(pick);
    return got;
}

static int g_no_player;

/* The opponents of the mode's option (Opponents of the mode, at most the rFm's Max Opponents outside a championship).
   Outside a championship the field (the game's Value) is that number plus the local player's car, held to 1 and to the
   event's Max Vehicles (its block of the track's GDB; 104 without the key): the cars drawn are that field less the
   player's. */
static int mode_opponents(void) {
    const Rfm *rfm = current_rfm();
    const SettingDef *def = settings_find(g_game_mode == GAME_MODE_CHAMPIONSHIP ? "APP_SPINBOX_CH_NUMOPPONENTS" : "APP_SPINBOX_GAMEOPT_OPPONENTS");
    int n = def ? (int)settings_get(def) : 0;
    if (n < 0) n = 0;
    if (g_game_mode != GAME_MODE_CHAMPIONSHIP && rfm && rfm->max_opponents > 0 && n > rfm->max_opponents) n = rfm->max_opponents;
    if (g_game_mode != GAME_MODE_CHAMPIONSHIP) {
        const char *mv;
        int field = n + (g_no_player ? 0 : 1), most = GAME_FIELD_MAX;
        lookups_set();
        mv = season_gdb_key("Max Vehicles");
        if (mv) most = (int)atol(mv);
        /* The game's order: at least 1, else held to the key (a key of 0 or less leaves no car). */
        if (field >= 1) {
            if (field > most) field = most;
        } else {
            field = 1;
        }
        n = field - (g_no_player ? 0 : 1);
        if (n < 0) n = 0;
    }
    return n;
}

/* The catalogue index of a .cch vehicle path: the whole path, else the file's name, without case. */
int catalog_of_cch(const char *file) {
    char full[PATH_CAP];
    const char *base = file, *q;
    int i;
    if (!g_cat || !file || !file[0]) return -1;
    for (q = file; *q; q++) {
        if (*q == '\\' || *q == '/') base = q + 1;
    }
    career_full_path(&g_career, file, full, sizeof(full));
    for (i = 0; i < g_cat->vehicle_count; i++) {
        if (strcasecmp(g_cat->vehicles[i].path, full) == 0) return i;
    }
    for (i = 0; i < g_cat->vehicle_count; i++) {
        const char *b = g_cat->vehicles[i].path, *r;
        for (r = b; *r; r++) {
            if (*r == '/' || *r == '\\') b = r + 1;
        }
        if (strcasecmp(b, base) == 0) return i;
    }
    return -1;
}

/* The season's entries as the field: entry d's VEH and its driver. */
static void field_from_season(const CareerSeason *cs) {
    int a = career_season_opponents(cs), d;
    field_room(a);
    g_field_n = 0;
    for (d = 0; d < a; d++) {
        g_field[g_field_n] = catalog_of_cch(cs->entry[d].veh_file);
        str_copy(g_field_name[g_field_n], sizeof(g_field_name[0]), cs->entry[d].name);
        g_field_n++;
    }
    g_field_on = 1;
    g_field_champ = 1;
}

/* A new weekend's field (DynMan::Init): a championship takes its season's entries; Test Day with Private Test Day has
   none; otherwise the draw of the mode's opponents with the player's vehicle taken. */
/* The kiosk's session without the local player's car (apps.h; g_no_player above). */
void apps_set_no_player(int on) {
    g_no_player = on != 0;
}

int g_dedicated;

void apps_set_dedicated(int on) {
    g_dedicated = on != 0;
}

void apps_weekend_field(void) {
    const CareerSeason *cs = career_current_season(&g_career);
    const char *taken[1];
    int n;
    /* The menus left for a track: the profile's general save writes the career (spec_championnat 7). */
    if (g_career.path[0]) career_save(&g_career);
    g_field_on = 0;
    g_field_n = 0;
    g_field_champ = 0;
    if (g_field_code) memset(g_field_code, 0, (size_t)g_field_cap * sizeof(*g_field_code));
    if (replay_field_on()) return;
    /* A multiplayer client: the cars come from the server's vehicle records (apps_net_entry_add), none is drawn. */
    if (g_net_field) {
        g_field_on = 1;
        return;
    }
    if (g_game_mode == GAME_MODE_CHAMPIONSHIP && cs) {
        field_from_season(cs);
        return;
    }
    g_field_on = 1;
    /* A private test day (Private Test Day, 1 by default): the player alone (spec_seances 6.1). */
    if (g_game_mode == GAME_MODE_PRACTICE && settings_value("Private Test Day", 1) > 0.5f) return;
    pool_fill();
    /* A multiplayer weekend's server starts with Minimum AI cars (spec_multijoueur 8.6, 8.7: the AI are the server's,
       added by Add AI). */
    n = g_game_mode == GAME_MODE_MULTIPLAYER ? (int)net_option("Minimum AI", 0) : mode_opponents();
    field_room(n);
    taken[0] = apps_vehicle_path();
    /* Without the local player's car (the kiosk): the player's vehicle is not taken (its name empty). */
    g_field_n = draw_from_pool(n, taken, g_no_player ? 0 : 1, g_field);
    for (n = 0; n < g_field_n; n++) str_copy(g_field_name[n], sizeof(g_field_name[0]), veh_driver(&g_cat->vehicles[g_field[n]]));
}

/* A multiplayer entry's upgrade code as its machine sent it (apps_ai_upgrade_code); 0 none. */
int net_entry_code(int nth, unsigned char *code) {
    if (!g_field_on || nth < 0 || nth >= g_field_n || !g_field_code || !g_field_code[nth][8]) return 0;
    memcpy(code, g_field_code[nth], 8);
    return 1;
}

/* The multiplayer (net.c): a client's field is the server's cars (on), none drawn. */
void apps_net_field(int on) {
    g_net_field = on != 0;
}

/* A car of the multiplayer's session joins the weekend's field as the next entry (net.c: a client's car on the server,
   every other car on a client): its VEH by file name among the installed vehicles, its driver's name, its upgrade code
   (0: the VEH's own); the entry's index, -1 when the vehicle is not installed ("Vehicle File Missing",
   spec_multijoueur 13.5). The next ai_add takes it. */
int apps_net_entry_add(const char *veh_file, const char *driver, const unsigned char *code) {
    const CatalogItem *car = vehicle_named(veh_file ? veh_file : "");
    int n;
    if (!car || !g_cat) return -1;
    g_field_on = 1;
    n = g_field_n;
    field_room(n + 1);
    g_field[n] = (int)(car - g_cat->vehicles);
    str_copy(g_field_name[n], sizeof(g_field_name[0]), driver && driver[0] ? driver : veh_driver(car));
    memset(g_field_code[n], 0, sizeof(g_field_code[0]));
    if (code) {
        memcpy(g_field_code[n], code, 8);
        g_field_code[n][8] = 1;
    }
    g_field_n = n + 1;
    return n;
}

/* A VEH of the installed vehicles by its file name (a passenger's car must be there: "Vehicle File Missing"). */
int apps_net_vehicle_known(const char *veh_file) {
    return vehicle_named(veh_file ? veh_file : "") != 0;
}

int apps_net_track_known(const char *gdb_file) {
    int i;
    for (i = 0; g_cat && gdb_file && gdb_file[0] && i < g_cat->track_count; i++) {
        const char *p = g_cat->tracks[i].path, *b = p, *c;
        for (c = p; *c; c++) {
            if (*c == '/' || *c == '\\') b = c + 1;
        }
        if (strcasecmp(b, gdb_file) == 0) return 1;
    }
    return 0;
}

/* The archives of Mods mounted again (remount 0: as they are, their reading changed: the multiplayer session's
   archives) and the lists read again (a download added an archive; the folders of Mods left out or brought back,
   apps_mods_online); the series in use opened again when it is still there (else none). */
void lists_reload_ex(const char *why, int remount) {
    const Rfm *rfm = apps_rfm();
    char file[64] = "";
    uint64_t t0 = thread_now_us();
    char line[240];
    if (rfm) str_copy(file, sizeof(file), rfm->file);
    if (remount) modfs_remount(g_game_root, plat_mods_disabled(), rfm ? rfm->path : "", apps_log);
    /* The career of the series is saved before its deals go with the catalogue (as series_files does). */
    if (g_career.path[0]) career_save(&g_career);
    career_close(&g_career);
    memset(&g_career, 0, sizeof(g_career));
    content_scan(g_game_root);
    rfm_scan(g_game_root, &g_rfms);
    g_rfm = file[0] ? rfm_find(&g_rfms, file) : -1;
    deals_build();
    g_upgrades_for[0] = 0;
    sound_files_changed();
    /* The series in use opened again over the new catalogue (its filter of the vehicles and the tracks, its career):
       apps_test_series opens only another series, so that a join whose series was already the current one found its new
       car and its track out of the old filter ("not found in the series", seen when the series' rFm had come by a
       download that stopped before). */
    if (g_rfm >= 0) open_mod(g_rfm);
    snprintf(line, sizeof(line), "%s: %d series, %d vehicles, %d tracks (%.0f ms)", why, g_rfms.count, g_cat ? g_cat->vehicle_count : 0,
             g_cat ? g_cat->track_count : 0, (double)(thread_now_us() - t0) / 1000.0);
    apps_log(line);
}

void lists_reload(const char *why) {
    lists_reload_ex(why, 1);
}

void apps_net_lists_reload(void) {
    lists_reload("netdl: the lists read again after the download");
}

int apps_ai_count(void) {
    if (replay_field_on()) return g_rf_count;
    if (g_field_on) return g_field_n;
    if (g_game_mode == GAME_MODE_PRACTICE && settings_value("Private Test Day", 1) > 0.5f) return 0;
    pool_fill();
    if (!g_cat || g_pool_count == 0) return 0;
    return mode_opponents();
}

/* Add AI: one more drawn, every car of the session taken (the player's and the weekend's entries). */
static void field_add_one(void) {
    const char **taken;
    int nt = 0, d, got;
    if (!g_cat) return;
    pool_fill();
    taken = xmalloc((size_t)(g_field_n + 1) * sizeof(char *));
    taken[nt++] = apps_vehicle_path();
    for (d = 0; d < g_field_n; d++) {
        if (g_field[d] >= 0) taken[nt++] = g_cat->vehicles[g_field[d]].path;
    }
    field_room(g_field_n + 1);
    got = draw_from_pool(1, taken, nt, &g_field[g_field_n]);
    free(taken);
    if (got > 0) {
        str_copy(g_field_name[g_field_n], sizeof(g_field_name[0]), veh_driver(&g_cat->vehicles[g_field[g_field_n]]));
        g_field_n++;
    }
}

static const CatalogItem *ai_nth(int nth) {
    if (replay_field_on()) return nth >= 0 && nth < g_rf_count ? g_rf_item[nth] : 0;
    if (!g_cat || nth < 0) return 0;
    if (g_field_on) {
        if (nth == g_field_n && !g_field_champ) field_add_one();
        return nth < g_field_n && g_field[nth] >= 0 ? &g_cat->vehicles[g_field[nth]] : 0;
    }
    pool_fill();
    if (g_pool_count == 0) return 0;
    return &g_cat->vehicles[g_pool[nth % g_pool_count]];
}

/* The driver's name of entry nth: the season's, else the VEH's (Driver1, Driver), else its label. */
static const char *ai_driver_name(int nth, const CatalogItem *car) {
    if (replay_field_on()) return car ? (car->label[0] ? car->label : car->stem) : "";
    if (g_field_on && nth >= 0 && nth < g_field_n && g_field_name[nth][0]) return g_field_name[nth];
    if (car && veh_driver(car)[0]) return veh_driver(car);
    return car ? (car->label[0] ? car->label : car->stem) : "";
}

struct ClassPick {
    char *out;
    size_t cap;
    int found;
};

static void first_class_cb(const char *token, void *ctx) {
    struct ClassPick *pick = ctx;
    if (pick->found || opp_flag(token)) return;
    str_copy(pick->out, pick->cap, token);
    pick->found = 1;
}

static void first_class(const char *classes, char *out, size_t cap) {
    struct ClassPick pick;
    if (!out || cap < 1) return;
    out[0] = 0;
    pick.out = out;
    pick.cap = cap;
    pick.found = 0;
    opp_each_token(classes, first_class_cb, &pick);
}

int apps_ai_paint(int nth, char *dir, size_t dcap, char *livery, size_t lcap) {
    const CatalogItem *car = ai_nth(nth);
    const char *paint;
    if (dir && dcap) dir[0] = 0;
    if (livery && lcap) livery[0] = 0;
    if (!car) return 0;
    paint = content_field(car, "DefaultLivery");
    if (!paint[0]) return 0;
    if (dir && dcap) parent_of(car->path, dir, dcap);
    if (livery && lcap) str_copy(livery, lcap, paint);
    return 1;
}

/* The safety car (spec_safetycar 3.3.1): in the game's own list of the mod, which also holds its pace cars, the VEH
   whose file name is the rFm's SafetyCar (safetycar.veh without the key), else the list's first VEH in its order by
   "Category,Team". F1 (2000) by RVR names a file it does not have: its own pace car, the Mercedes, is first.
   ~Empty Safety Car Is None: none (0) for an rFm whose SafetyCar line has no name. */
const CatalogItem *safety_car_vehicle(const Rfm *rfm) {
    const CatalogItem *pick;
    if (rfm && rfm->safety_car_empty && port_on(PORT_EMPTY_SAFETY_CAR_NONE)) return 0;
    pick = content_list_find(g_cat, rfm && rfm->safety_car[0] ? rfm->safety_car : "safetycar.veh");
    return pick ? pick : content_list_head(g_cat);
}

/* The current rFm's safety car, with its folder and DefaultLivery. */
int apps_safety_car(char *path, size_t cap, char *dir, size_t dcap, char *livery, size_t lcap) {
    const CatalogItem *pick = safety_car_vehicle(apps_rfm());
    if (path && cap) path[0] = 0;
    if (dir && dcap) dir[0] = 0;
    if (livery && lcap) livery[0] = 0;
    if (!pick) return 0;
    if (path && cap) str_copy(path, cap, pick->path);
    if (dir && dcap) parent_of(pick->path, dir, dcap);
    if (livery && lcap) str_copy(livery, lcap, content_field(pick, "DefaultLivery"));
    return 1;
}

int apps_ai_file(int nth, char *path, size_t cap) {
    const CatalogItem *car = ai_nth(nth);
    if (!path || cap < 2) return 0;
    path[0] = 0;
    if (!car || !car->path[0]) return 0;
    str_copy(path, cap, car->path);
    return 1;
}

int apps_ai_info(int nth, char *name, size_t ncap, char *team, size_t tcap, char *cls, size_t ccap) {
    const CatalogItem *car = ai_nth(nth);
    if (!car) return 0;
    /* The slot's driver: the season's name, else the VEH's Driver1 or Driver. */
    if (name && ncap) str_copy(name, ncap, ai_driver_name(nth, car));
    if (team && tcap) str_copy(team, tcap, car->team);
    if (cls && ccap) first_class(car->classes, cls, ccap);
    return 1;
}

void apps_driver(char *name, size_t ncap, char *team, size_t tcap, char *cls, size_t ccap) {
    const CatalogItem *car = g_cat ? content_selected_vehicle(g_cat) : 0;
    if (name && ncap) str_copy(name, ncap, g_player_name[0] ? g_player_name : "Player");
    if (team && tcap) str_copy(team, tcap, car ? car->team : "");
    if (cls && ccap) first_class(car ? car->classes : "", cls, ccap);
}
