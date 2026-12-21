/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's survey tools of the catalogue (autotest.txt): the catalogue's report, feelertest, carsurvey,
   soundsurvey, upsurvey, tracksurvey, matsurvey and partsurvey. */

#include "apps.h"

#include "apps_internal.h"
#include "common.h"
#include "content.h"
#include "fsutil.h"
#include "glview.h"
#include "modfs.h"
#include "physics.h"
#include "plat.h"
#include "race.h"
#include "rfm.h"
#include "settings.h"
#include "sndfmt.h"
#include "sound.h"
#include "spin.h"
#include "vehrefs.h"

#include <math.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>

/* The catalogue as a series sees it: its archive chosen (modfs_select, as open_mod does) and the catalogue read again
   when that changed one of its files. Returns 1 when it was read again (the career closed: catalog_read_again). */
static int catalog_under(const Rfm *rfm) {
    ModfsChange c;
    modfs_select(rfm ? rfm->path : "", 0, &c);
    if (c.catalog) catalog_read_again();
    return c.catalog != 0;
}

void apps_catalog_report(void (*log)(const char *line)) {
    char line[1024];
    int r, owned_only, read_again = 0;
    content_scan_report(line, sizeof(line));
    log(line);
    if (!g_cat) return;
    owned_only = g_cat->only_owned;
    for (r = 0; r < g_rfms.count; r++) {
        const Rfm *rfm = &g_rfms.items[r];
        char names[24][48];
        int counts[24], kinds = 0, i, k;
        size_t n;
        read_again |= catalog_under(rfm);
        g_cat->only_owned = 0;
        rfm_set_current(rfm);
        content_filter(g_cat, rfm, owned_test, 0);
        for (i = 0; i < g_cat->visible_count; i++) {
            const char *cat = g_cat->vehicles[g_cat->visible[i]].category;
            char top[48];
            size_t len = strcspn(cat, ",");
            if (len >= sizeof(top)) len = sizeof(top) - 1;
            memcpy(top, cat, len);
            top[len] = 0;
            for (k = 0; k < kinds && strcasecmp(names[k], top) != 0; k++) {
            }
            if (k == kinds && kinds < 24) {
                str_copy(names[kinds], sizeof(names[0]), top);
                counts[kinds++] = 0;
            }
            if (k < kinds) counts[k]++;
        }
        n = (size_t)snprintf(line, sizeof(line), "catalog: %s: %d cars, %d tracks, %d tree rows;", rfm->name, g_cat->visible_count,
                             g_cat->visible_track_count, g_cat->row_count);
        for (k = 0; k < kinds && n < sizeof(line); k++) {
            n += (size_t)snprintf(line + n, sizeof(line) - n, " %s %d", names[k][0] ? names[k] : "-", counts[k]);
        }
        log(line);
        content_filter_report(line, sizeof(line));
        log(line);
        {
            const CatalogItem *sc = safety_car_vehicle(rfm);
            snprintf(line, sizeof(line), "catalog: %s: safety car %s", rfm->name, sc ? sc->path : "none");
            log(line);
        }
    }
    read_again |= catalog_under(current_rfm());
    g_cat->only_owned = owned_only;
    rfm_set_current(current_rfm());
    content_filter(g_cat, current_rfm(), owned_test, 0);
    /* Each series counted with its own archive read the catalogue again: the series in use opened again over it (its
       career, closed with the catalogue), as lists_reload_ex does. */
    if (read_again && g_rfm >= 0) open_mod(g_rfm);
    reset_tree();
    {
        /* Every vehicle's skins at once (the menu makes them one car at a time): counts, time, control values of
           spec_modeles_voiture 6.4.5. */
        static const char *const k_probe[] = {"NSC06_01", "ADVAN_L25", "r_Trainer12", "rF305", "rfactor_20", "Proton01", "GTS_13",
                                             "form06_01", "evoivtrck_01"};
        int none = 0, one = 0, more = 0, i, lists;
        unsigned total, most;
        for (i = 0; i < g_cat->vehicle_count; i++) {
            const SkinEntry *e;
            int n = content_skins(&g_cat->vehicles[i], &e), k;
            if (n == 0) none++;
            else if (n == 1) one++;
            else more++;
            for (k = 0; k < (int)(sizeof(k_probe) / sizeof(k_probe[0])); k++) {
                if (strcasecmp(g_cat->vehicles[i].stem, k_probe[k]) == 0) {
                    snprintf(line, sizeof(line), "skins: %s: %d entries%s%s%s%s%s%s%s", g_cat->vehicles[i].stem, n, n ? ", " : "",
                             n ? e[0].path : "", n ? " label \"" : "", n ? e[0].label : "", n ? "\" painter \"" : "", n ? e[0].painter : "",
                             n ? "\"" : "");
                    log(line);
                }
            }
        }
        content_skin_stats(&lists, &total, &most);
        snprintf(line, sizeof(line), "skins: %d vehicles: %d with none, %d with one, %d with more; %d lists in %u ms (longest %u us)",
                 g_cat->vehicle_count, none, one, more, lists, total / 1000u, most);
        log(line);
    }
}

/* Emulator test "feeltest" (autotest.txt; PORTING "Generated feelers"): every VEH the scan of an installed series
   accepts (content_filter of each rFm; the VEH tested under the series that takes it with the deepest VehiclesDir,
   its own mod's, with that series' VehiclesDir and TBC registry: under another, <VEHDIR> misses its files, in the game
   too), its race model loaded as an opponent's (Opponent Detail, its textures left aside) and
   its physics read as an AI car's (phys_def_load): a line each on its collision feelers, then the totals. Every car must
   end with the game's 13 feelers, none with 0. One model at a time; the next car of the same folder and GEN keeps it.
   only: a part of the path the VEH must hold (case ignored), empty for all. parts ("parttest"): a line more for each
   piece the car can lose. */

/* matsurvey's PART: one of the parts joined by '+' (A+B+C) in the path. */
static int has_any(const char *hay, const char *list) {
    char one[64];
    const char *p = list;
    while (*p) {
        size_t n = strcspn(p, "+");
        if (n > 0 && n < sizeof(one)) {
            memcpy(one, p, n);
            one[n] = 0;
            if (str_contains_ci(hay, one)) return 1;
        }
        p += n;
        if (*p == '+') p++;
    }
    return 0;
}

void apps_feeler_test(void (*log)(const char *line), const char *only, int parts) {
    char line[600], prev_dir[PATH_CAP] = "", prev_gen[96] = "";
    signed char *best;
    void *car;
    int i, r, n = 0, series = 0, all13 = 0, none = 0, short_of = 0, no_model = 0, unread = 0, no_body = 0;
    int read_total = 0, gen_total = 0, gen_cars = 0, wing_cars = 0;
    uint64_t t0 = thread_now_us();
    if (!g_cat || g_cat->vehicle_count <= 0) {
        log("feeltest: no catalog");
        return;
    }
    best = malloc((size_t)g_cat->vehicle_count);
    car = malloc((size_t)phys_state_bytes());
    if (!best || !car || g_rfms.count > 127) {
        free(best);
        free(car);
        log("feeltest: no memory");
        return;
    }
    memset(best, -1, (size_t)g_cat->vehicle_count);
    for (r = 0; r < g_rfms.count; r++) {
        rfm_set_current(&g_rfms.items[r]);
        content_filter(g_cat, &g_rfms.items[r], owned_test, 0);
        for (i = 0; i < g_cat->vehicle_count; i++) {
            if (!content_vehicle_accepted(&g_cat->vehicles[i])) continue;
            if (best[i] < 0 || strlen(g_rfms.items[r].vehicles_dir) > strlen(g_rfms.items[(int)best[i]].vehicles_dir))
                best[i] = (signed char)r;
            if (parts) {
                /* Each series' cars, for the census of its pieces (the car's lines come under the series that takes it with
                   the deepest VehiclesDir). */
                const char *shown = strstr(g_cat->vehicles[i].path, "Vehicles/");
                snprintf(line, sizeof(line), "parttest series [%s] takes %s", g_rfms.items[r].name, shown ? shown + 9 : g_cat->vehicles[i].path);
                log(line);
            }
        }
    }
    for (r = 0; r < g_rfms.count; r++) {
        const Rfm *rfm = &g_rfms.items[r];
        rfm_set_current(rfm);
        spin_set_vehicles_dir(rfm->vehicles_dir);
        content_filter(g_cat, rfm, owned_test, 0);
        series++;
        for (i = 0; i < g_cat->vehicle_count; i++) {
            const CatalogItem *v = &g_cat->vehicles[i];
            const char *shown = strstr(v->path, "Vehicles/");
            char dir[PATH_CAP], gen[96];
            int body, ok, on = 0, rd = 0, gn = 0, wg = 0, model = 0;
            if (best[i] != r) continue;
            if (only && only[0] && !str_contains_ci(v->path, only)) continue;
            n++;
            parent_of(v->path, dir, sizeof(dir));
            if (!spin_veh_graphics(v->path, gen, sizeof(gen))) gen[0] = 0;
            if (strcmp(dir, prev_dir) != 0 || strcasecmp(gen, prev_gen) != 0) spin_drop_bodies();
            str_copy(prev_dir, sizeof(prev_dir), dir);
            str_copy(prev_gen, sizeof(prev_gen), gen);
            spin_bodies_begin();
            body = spin_load_body(v->path);
            phys_defs_clear();
            ok = phys_def_load(v->path, body, car);
            if (ok) on = phys_def_feelers(phys_state_def(car), &rd, &gn, &wg, &model);
            if (!body) no_body++;
            if (!ok) unread++;
            else if (on == 13) all13++;
            else if (on == 0) none++;
            else short_of++;
            if (ok && !model) no_model++;
            read_total += rd;
            gen_total += gn;
            gen_cars += gn > 0;
            wing_cars += wg;
            snprintf(line, sizeof(line), "feeltest %d [%s] %s: body %d, %s", n, rfm->name, shown ? shown + 9 : v->path, body,
                     ok ? phys_def_feelers_note(phys_state_def(car)) : "physics unreadable");
            log(line);
            if (parts && ok) {
                /* "parttest" (PORTING "Detached parts: what can come off, and the pieces' centring (the game's rule)"): each piece the car can lose,
                   its instance's GMT pivot and its centred origin, their distance to the body's box surface, and what the
                   damage measures it from with its threshold and draw. */
                int bit;
                for (bit = 0; bit < PHYS_GONE_N; bit++) {
                    SpinPieceInfo pi;
                    PhysPartDamage pd;
                    if (!spin_piece_info(body, bit, &pi) || !phys_state_part_damage(car, bit, &pd)) continue;
                    snprintf(line, sizeof(line),
                             "parttest %d [%s] %s: %s pivot (%.3f %.3f %.3f) centred (%.3f %.3f %.3f)%s, to the body's sides %.3f -> %.3f m; "
                             "damage point (%.3f %.3f %.3f)%s, threshold %.0f, draw %.2f, radius %.2f + %.6f J up to %.2f; body z %.3f to %.3f; with wheel %d; farthest vertex %.2f -> %.2f m",
                             n, rfm->name, shown ? shown + 9 : v->path, pi.name, pi.pivot0[0], pi.pivot0[1], pi.pivot0[2], pi.origin[0],
                             pi.origin[1], pi.origin[2], pi.turned ? " (turned GMT)" : "", pi.edge0, pi.edge, pd.pos[0], pd.pos[1], pd.pos[2],
                             pd.from_file ? " (damage file)" : "", pd.detach, pd.random, pd.radius_add, pd.radius_mult, pd.radius_max,
                             pi.body_lo[2], pi.body_hi[2], pd.with_wheel, pi.reach0, pi.reach);
                    log(line);
                }
            }
        }
        /* A series' models go before the next series' VehiclesDir. */
        spin_drop_bodies();
        prev_dir[0] = 0;
    }
    phys_defs_clear();
    rfm_set_current(current_rfm());
    spin_set_vehicles_dir(current_rfm() ? current_rfm()->vehicles_dir : "");
    content_filter(g_cat, current_rfm(), owned_test, 0);
    reset_tree();
    snprintf(line, sizeof(line),
             "feeltest done: %d VEH accepted by %d series; 13 feelers %d, none %d, between %d, physics unreadable %d, no race model %d "
             "(no model loaded %d); feelers read %d, generated %d (in %d cars), top rear on the rear wing in %d cars; %u s",
             n, series, all13, none, short_of, unread, no_model, no_body, read_total, gen_total, gen_cars, wing_cars,
             (unsigned)((thread_now_us() - t0) / 1000000u));
    log(line);
    free(best);
    free(car);
}

/* ---- port tool "carsurvey" (autotest.txt; "carsurvey=PART": only the VEH whose path holds PART) ----
   Every VEH a series accepts, under the series that takes it with the deepest VehiclesDir (feeltest's), that series'
   archive chosen (modfs_select) as when the game opens it: each car loaded as the game loads it for a session, no texel
   and no sample read: its VEH's files found by the game's rule (veh_ref_find), its race model's files and textures
   through its GEN's window (spin_survey), its livery, its lamps and mirrors (spin_survey_lamps), its physics
   (phys_def_load) and tyre file, its cameras (race_survey_cams), its sounds (sound_survey: the .sfx and every sample,
   found the game's way or only the port's, taken or refused by audio_probe), and every line its load wrote in the log.
   A block a car in <port folder>/carsurvey.txt, then the totals by cause and the names missing most often. */

typedef struct SvCount {
    char *name;
    int cars, last;
} SvCount;

typedef struct Survey {
    char *buf;
    size_t n, cap;
    int car;
    /* this car's counts */
    int files, files_missing, tex, tex_missing, skin_missing, paths_missing, mas_missing;
    int snd, snd_missing, snd_port, snd_refused, snd_long, sfx_missing, logs;
    SvCount *miss;
    int nmiss, capmiss;
} Survey;

static void sv_add(Survey *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void sv_add(Survey *s, const char *fmt, ...) {
    va_list ap;
    int k;
    if (s->n + 4096 > s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 65536;
        while (cap < s->n + 4096) cap *= 2;
        s->buf = xrealloc(s->buf, cap);
        s->cap = cap;
    }
    va_start(ap, fmt);
    k = vsnprintf(s->buf + s->n, s->cap - s->n - 2, fmt, ap);
    va_end(ap);
    if (k < 0) k = 0;
    if ((size_t)k > s->cap - s->n - 3) k = (int)(s->cap - s->n - 3);
    s->n += (size_t)k;
    s->buf[s->n++] = '\r';
    s->buf[s->n++] = '\n';
}

/* Text added as it is (its lines already ended). */
static void sv_put(Survey *s, const char *text, size_t len) {
    if (s->n + len + 2 > s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 65536;
        while (cap < s->n + len + 2) cap *= 2;
        s->buf = xrealloc(s->buf, cap);
        s->cap = cap;
    }
    memcpy(s->buf + s->n, text, len);
    s->n += len;
}

/* A name missing, counted once a car (the table of the most frequent). */
static void sv_miss(Survey *s, const char *kind, const char *name) {
    char key[200];
    int i;
    snprintf(key, sizeof(key), "%s %s", kind, name);
    for (i = 0; i < s->nmiss; i++) {
        if (strcasecmp(s->miss[i].name, key) == 0) {
            if (s->miss[i].last != s->car) s->miss[i].cars++;
            s->miss[i].last = s->car;
            return;
        }
    }
    if (s->nmiss == s->capmiss) {
        s->capmiss = s->capmiss ? s->capmiss * 2 : 256;
        s->miss = xrealloc(s->miss, (size_t)s->capmiss * sizeof(SvCount));
    }
    s->miss[s->nmiss].name = xstrdup(key);
    s->miss[s->nmiss].cars = 1;
    s->miss[s->nmiss].last = s->car;
    s->nmiss++;
}

static Survey *g_sv;

static void sv_log(const char *line) {
    if (g_sv && line) {
        g_sv->logs++;
        sv_add(g_sv, "  log: %s", line);
    }
}

static void sv_spin(void *ctx, int kind, const char *name, const char *where) {
    Survey *s = ctx;
    static const char *const what[] = {"file", "texture", "livery", "SearchPath", "MASFile"};
    if (kind == SPIN_SURVEY_FILE) {
        /* A model (GMT) missing counts; another name is one the load tries among others (a gauge's .dds then .tga, the
           mirror's MIRROR.DDS then MIRROR.BMP): listed, not counted. */
        size_t nl = strlen(name);
        int gmt = nl > 4 && strcasecmp(name + nl - 4, ".gmt") == 0;
        s->files++;
        s->files_missing += !where && gmt;
        if (!where && !gmt) {
            sv_add(s, "  file %s: not in the window (a name tried among others)", name);
            return;
        }
    } else if (kind == SPIN_SURVEY_TEX) {
        s->tex++;
        s->tex_missing += !where;
    } else if (kind == SPIN_SURVEY_SKIN) {
        s->skin_missing += !where;
    } else if (kind == SPIN_SURVEY_PATH) {
        s->paths_missing += !where;
    } else if (kind == SPIN_SURVEY_MAS) {
        s->mas_missing += !where;
    }
    /* Files and textures found: counted, not listed; the rest listed. */
    if (!where) {
        sv_add(s, "  %s %s: MISSING", what[kind], name);
        sv_miss(s, what[kind], name);
    } else if (kind != SPIN_SURVEY_FILE && kind != SPIN_SURVEY_TEX) {
        sv_add(s, "  %s %s: %s", what[kind], name, where);
    }
}

static void sv_sound(void *ctx, const SoundSurveyItem *it) {
    Survey *s = ctx;
    if (it->kind == SOUND_SURVEY_BANK) {
        s->sfx_missing += !it->where;
        sv_add(s, "  sfx: Sounds=%s -> %s", it->name, it->where ? it->where : "NOT FOUND (default.sfx alone)");
        if (!it->where) sv_miss(s, "sfx", it->name);
        return;
    }
    if (it->kind == SOUND_SURVEY_DEFAULTS) {
        sv_add(s, "  sfx: default.sfx -> %s", it->where ? it->where : "none");
        return;
    }
    if (it->kind == SOUND_SURVEY_UPGRADES) {
        sv_add(s, "  sfx: %s SFX= lines of its upgrade levels (%s)", it->name, it->why);
        return;
    }
    if (it->kind == SOUND_SURVEY_LONG) {
        s->snd_long++;
        sv_add(s, "  sfx line longer than the port keeps (%d bytes): %s=%s", SFX_PATH - 1, it->name, it->why);
        return;
    }
    s->snd++;
    if (it->kind == SOUND_SURVEY_MISSING) {
        s->snd_missing++;
        sv_miss(s, "sample", it->name);
        sv_add(s, "  sound %s: %s: MISSING", it->slot, it->name);
    } else {
        s->snd_port += it->kind == SOUND_SURVEY_PORT;
        s->snd_refused += it->why != 0;
        if (it->why) sv_miss(s, "refused", it->name);
        sv_add(s, "  sound %s: %s -> %s%s%s%s", it->slot, it->name, it->where, it->kind == SOUND_SURVEY_PORT ? " (ONLY THE PORT'S WAY)" : "",
               it->why ? ": REFUSED, " : "", it->why ? it->why : "");
    }
}

/* A key's value in a VEH or HDV text: the first line whose key (before '=', its blanks off) is key, without case; the
   value without its quotes, its // comment and its blanks. */
static int sv_value(const char *text, const char *key, char *out, size_t cap) {
    const char *p = text;
    size_t k = strlen(key);
    out[0] = 0;
    while (p && *p) {
        const char *e = strchr(p, '\n'), *q = p, *eq;
        size_t n = e ? (size_t)(e - p) : strlen(p);
        while (*q == ' ' || *q == '\t') q++;
        eq = memchr(q, '=', n - (size_t)(q - p));
        if (eq) {
            const char *ke = eq;
            while (ke > q && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
            if ((size_t)(ke - q) == k && strncasecmp(q, key, k) == 0) {
                char *cut;
                size_t m = n - (size_t)(eq + 1 - p);
                if (m >= cap) m = cap - 1;
                memcpy(out, eq + 1, m);
                out[m] = 0;
                if ((cut = strstr(out, "//")) != 0) *cut = 0;
                for (cut = out; *cut; cut++) {
                    if (*cut == '"' || *cut == '\r') *cut = ' ';
                }
                str_copy(out, cap, str_trim(out));
                return 1;
            }
        }
        p = e ? e + 1 : 0;
    }
    return 0;
}

/* A VEH key's file as the game finds it (spec_shared 1: the name, ext added without a dot, from the VEH's folder up
   to VehiclesDir). */
static void sv_ref(Survey *s, const char *veh_path, const CatalogItem *v, const char *key, const char *ext, const char *dflt, int *missing) {
    char dir[PATH_CAP], path[PATH_CAP];
    const char *val = content_field(v, key);
    char raw[160] = "";
    if (!val || !val[0]) {
        /* not a key the catalogue keeps: read from the VEH */
        uint8_t *text = 0;
        size_t size = 0;
        if (read_file(veh_path, &text, &size)) {
            sv_value((const char *)text, key, raw, sizeof(raw));
            free(text);
        }
        val = raw;
    }
    if (!val[0] && !dflt) return;
    parent_of(veh_path, dir, sizeof(dir));
    if (veh_ref_find(dir, vref_vehicles_dir(), val[0] ? val : dflt, ext, path, sizeof(path))) {
        sv_add(s, "  veh %s=%s -> %s", key, val[0] ? val : dflt, path);
    } else {
        (*missing)++;
        sv_add(s, "  veh %s=%s: MISSING (from the VEH's folder up to VehiclesDir %s)", key, val[0] ? val : dflt, vref_vehicles_dir());
        sv_miss(s, key, val[0] ? val : dflt);
    }
}

static int sv_count_order(const void *a, const void *b) {
    const SvCount *x = a, *y = b;
    return y->cars - x->cars;
}

/* Each car's series: the series that accepts it with the deepest VehiclesDir (best[i], -1: none). */
static void deepest_series_of_cars(signed char *best) {
    int i, r;
    memset(best, -1, (size_t)g_cat->vehicle_count);
    for (r = 0; r < g_rfms.count; r++) {
        rfm_set_current(&g_rfms.items[r]);
        content_filter(g_cat, &g_rfms.items[r], owned_test, 0);
        for (i = 0; i < g_cat->vehicle_count; i++) {
            if (!content_vehicle_accepted(&g_cat->vehicles[i])) continue;
            if (best[i] < 0 || strlen(g_rfms.items[r].vehicles_dir) > strlen(g_rfms.items[(int)best[i]].vehicles_dir)) best[i] = (signed char)r;
        }
    }
}

/* carsurvey's counts: the cars with each cause, and the files, textures and samples asked over all the cars. */
typedef struct CarSurveyCounts {
    int veh_file_missing, no_model, window_file_missing, texture_missing, livery_missing, search_path_missing, mas_missing;
    int physics_unreadable, tbc_missing, no_head_lamp, no_glow, no_brake_lamp, cams_missing, sfx_missing, sample_missing;
    int sample_port_only, sample_refused, sfx_cut, logged;
    long files, files_missing, textures, textures_missing, samples, samples_missing, samples_port_only, samples_refused;
} CarSurveyCounts;

/* What became of a model's meshes (spin.h SpinPartSurvey), by cause, in the order of k_part_cause: the counts of
   carsurvey's race models and of partsurvey's showroom models. */
enum { PART_ITEMS = 18 };
static const char *const k_part_cause[PART_ITEMS] = {
    "meshes taken from the showroom's files though the car's window holds them", "meshes not found",
    "meshes not read as a GMT", "GEN lines whose folder or archive was not found", "empty meshes or parts",
    "parts of an instance switched off", "parts of a visibility mask the run has not",
    "parts of the cockpit's view only", "blended parts without a texture",
    "parts outside their LOD at 5 m, no level of their instance drawn",
    "parts outside their LOD at 5 m, another level drawn (the game's LOD)",
    "textures read from the window's own file, not the .DDS of the pack's MAS of another folder "
    "(the port's earlier versions read that .DDS)",
    "of them, the cube of a cube stage (from that 2D .DDS the port's earlier versions got the game's "
    "filled cube: magenta in a DXT3 or DXT5)",
    "MeshFile lines that load no mesh by the game's key rule (a token written before the key, or no value)",
    "meshes not drawn by the Render= or Visible= of their own line",
    "meshes not drawn by their instance's Render=",
    "parts drawn at no distance by the game's LOD (LODOut not past LODIn)",
    "compound tyres of the compounds not mounted (~Compound Tyre Meshes; the first compound mounted)"};

static void part_items(const SpinPartSurvey *ps, int item[PART_ITEMS]) {
    const int v[PART_ITEMS] = {ps->taken,     ps->missing,   ps->refused,  ps->absent,   ps->empty,    ps->off,
                               ps->vis,       ps->cockpit,   ps->bare,     ps->lod_none, ps->lod_other, ps->tex_kept,
                               ps->tex_cube,  ps->no_mesh,   ps->off_line, ps->off_inst, ps->lod_never,
                               ps->cmp_other};
    memcpy(item, v, sizeof(v));
}

/* A race model's census (spin_parts_end), kept by its body while the bodies stay loaded: a car whose model was loaded
   already (the same GEN and levels: no load, nothing noted) is given its census again. */
typedef struct PartNote {
    int body;
    SpinPartSurvey ps;
    char *text; /* its lines, each ending in CR LF */
} PartNote;

/* carsurvey's run: its file, the block being written, the counts, the previous car's model (the same folder and GEN:
   not read again) and the censuses of the models loaded. */
typedef struct CarSurveyRun {
    Survey sv;
    CarSurveyCounts counts;
    char out_path[PATH_CAP];
    void *car; /* a car's state, which its physics' load fills */
    void (*was_log)(const char *line);
    char prev_dir[PATH_CAP], prev_gen[96];
    int n;
    PartNote *notes;
    int notes_n, notes_cap;
    int part_cars[PART_ITEMS];
    long part_items[PART_ITEMS];
} CarSurveyRun;

/* "partlist" (test word): carsurvey and partsurvey list every instance and MeshFile request of a model. */
static int g_part_list;

void apps_survey_part_list(int on) {
    g_part_list = on;
}

/* The livery the VEH names (DefaultLivery, in its folder dir) and the skins the menus list. */
static void car_survey_livery(Survey *sv, const CatalogItem *v, const char *dir) {
    const char *liv = content_field(v, "DefaultLivery");
    const SkinEntry *skins = 0;
    char path[PATH_CAP];
    int nskins = content_skins(v, &skins);
    if (liv && liv[0]) {
        /* As a model's texture is looked for (spin_textures.c texture_files): the name's stem with .DDS, then the name. */
        char dds[200], *dot;
        str_copy(dds, sizeof(dds) - 5, liv);
        dot = strrchr(dds, '.');
        if (dot && !strchr(dot, '\\') && !strchr(dot, '/')) *dot = 0;
        strcat(dds, ".DDS");
        if (resolve_from(dir, dds, path, sizeof(path)) || resolve_from(dir, liv, path, sizeof(path)))
            sv_add(sv, "  veh DefaultLivery=%s -> %s; %d skins listed", liv, path, nskins);
        else {
            sv->skin_missing++;
            sv_miss(sv, "DefaultLivery", liv);
            sv_add(sv, "  veh DefaultLivery=%s: MISSING in the VEH's folder; %d skins listed", liv, nskins);
        }
    } else {
        sv_add(sv, "  veh DefaultLivery: none; %d skins listed", nskins);
    }
}

/* The bodies were dropped: their censuses with them. */
static void car_survey_notes_clear(CarSurveyRun *run) {
    int i;
    for (i = 0; i < run->notes_n; i++) free(run->notes[i].text);
    run->notes_n = 0;
}

static Survey g_part_lines;

static void part_line(const char *line) {
    sv_add(&g_part_lines, "  %s", line);
}

static void part_line_none(const char *line) {
    (void)line;
}

/* The race model's census, after its load (spin_parts_begin before it): its lines into the car's block, its causes
   counted; a model loaded already gives its kept census. */
static void car_survey_parts(CarSurveyRun *run, int body, const char *car) {
    SpinPartSurvey ps;
    int item[PART_ITEMS], i, k;
    PartNote *note = 0;
    if (body <= 0) {
        spin_parts_end(part_line_none, car, &ps);
        return;
    }
    g_part_lines.n = 0;
    spin_use_body(body);
    spin_parts_end(part_line, car, &ps);
    spin_use_body(0);
    for (i = 0; i < run->notes_n && run->notes[i].body != body; i++) {
    }
    if (i < run->notes_n) note = &run->notes[i];
    if (ps.loads > 0) {
        if (!note && LIST_ROOM(run->notes, run->notes_cap, run->notes_n + 1)) {
            note = &run->notes[run->notes_n++];
            note->text = 0;
        }
        if (note) {
            free(note->text);
            note->body = body;
            note->ps = ps;
            note->text = xmalloc(g_part_lines.n + 1);
            memcpy(note->text, g_part_lines.buf, g_part_lines.n);
            note->text[g_part_lines.n] = 0;
        }
        sv_put(&run->sv, g_part_lines.buf, g_part_lines.n);
    } else if (note) {
        ps = note->ps;
        sv_add(&run->sv, "  parts: the census of its model, loaded for an earlier car (body %d):", body);
        sv_put(&run->sv, note->text, strlen(note->text));
    } else {
        sv_add(&run->sv, "  parts: no census (its model was loaded before the census)");
        return;
    }
    part_items(&ps, item);
    for (k = 0; k < PART_ITEMS; k++) {
        run->part_cars[k] += item[k] > 0;
        run->part_items[k] += item[k];
    }
    sv_add(&run->sv,
           "  parts: meshes=%d parts=%d drawn=%d no_mesh=%d off_line=%d off_inst=%d missing=%d refused=%d empty=%d "
           "absent=%d off=%d vis=%d cockpit=%d bare=%d lod_none=%d lod_other=%d lod_never=%d cmp_other=%d",
           ps.meshes, ps.parts, ps.drawn, ps.no_mesh, ps.off_line, ps.off_inst, ps.missing, ps.refused, ps.empty,
           ps.absent, ps.off, ps.vis, ps.cockpit, ps.bare, ps.lod_none, ps.lod_other, ps.lod_never, ps.cmp_other);
}

/* The car loaded as a session loads it, every line its load writes going into its block: its race model (body, its
   number) and what became of its meshes, its physics (*ok: read), its sounds and its cameras (cams). */
static int car_survey_load(CarSurveyRun *run, const CatalogItem *v, char *cams, size_t cams_cap, int *ok) {
    const char *shown = strstr(v->path, "Vehicles/");
    int body;
    glview_set_log(sv_log);
    g_log_fn = sv_log;
    spin_survey(sv_spin, &run->sv);
    spin_bodies_begin();
    spin_parts_begin(g_part_list);
    body = spin_load_body(v->path);
    car_survey_parts(run, body, shown ? shown + 9 : v->path);
    spin_survey(0, 0);
    phys_defs_clear();
    *ok = phys_def_load(v->path, body, run->car);
    sound_survey(g_game_root, v->path, 0, sv_sound, &run->sv);
    race_survey_cams(v->path, cams, cams_cap);
    glview_set_log(run->was_log);
    g_log_fn = run->was_log;
    return body;
}

/* The HDV's TireBrand (tbc), found in the series' TBC registry (spec_shared 1.1.3: tbc_path, empty when not found). */
static void car_survey_tire_brand(const CatalogItem *v, const char *dir, char *tbc, size_t tbc_cap, char *tbc_path, size_t path_cap) {
    char hdv[PATH_CAP];
    uint8_t *text = 0;
    size_t size = 0;
    const char *hv = content_field(v, "HDVehicle");
    if (hv && hv[0] && veh_ref_find(dir, vref_vehicles_dir(), hv, ".hdv", hdv, sizeof(hdv)) && read_file(hdv, &text, &size)) {
        sv_value((const char *)text, "TireBrand", tbc, tbc_cap);
        free(text);
    }
    if (tbc[0] && !vref_tbc_find(tbc, tbc_path, path_cap)) tbc_path[0] = 0;
}

/* A car's causes added to the counts. */
static void car_survey_count(CarSurveyCounts *c, const Survey *sv, int ref_missing, int body, int ok, int tbc_missing, const char *lamps,
                             const char *cams) {
    int head = strstr(lamps, " head:") != 0;
    int brake = strstr(lamps, " brake:") != 0;
    int glow_missing = strstr(lamps, "NO glow mesh") != 0;
    c->no_head_lamp += !head && body > 0;
    c->no_brake_lamp += !brake && body > 0;
    c->no_glow += glow_missing;
    c->veh_file_missing += ref_missing > 0;
    c->no_model += body <= 0;
    c->window_file_missing += sv->files_missing > 0;
    c->texture_missing += sv->tex_missing > 0;
    c->livery_missing += sv->skin_missing > 0;
    c->search_path_missing += sv->paths_missing > 0;
    c->mas_missing += sv->mas_missing > 0;
    c->physics_unreadable += !ok;
    c->tbc_missing += tbc_missing;
    c->cams_missing += strstr(cams, "NOT FOUND") != 0;
    c->sfx_missing += sv->sfx_missing > 0;
    c->sample_missing += sv->snd_missing > 0;
    c->sample_port_only += sv->snd_port > 0;
    c->sample_refused += sv->snd_refused > 0;
    c->sfx_cut += sv->snd_long > 0;
    c->logged += sv->logs > 0;
    c->files += sv->files;
    c->files_missing += sv->files_missing;
    c->textures += sv->tex;
    c->textures_missing += sv->tex_missing;
    c->samples += sv->snd;
    c->samples_missing += sv->snd_missing;
    c->samples_port_only += sv->snd_port;
    c->samples_refused += sv->snd_refused;
}

/* One car's block, written to the survey's file: its VEH's files, its livery, its model and lamps, its physics and
   tyres, its cameras and sounds, then its summary. */
static void car_survey_one(CarSurveyRun *run, const Rfm *rfm, const CatalogItem *v) {
    static const char *const keys[][3] = {{"HDVehicle", ".hdv", 0}, {"Graphics", ".gen", 0}, {"Spinner", ".gen", 0}, {"Upgrades", ".ini", 0},
                                          {"Cockpit", ".ini", 0}, {"Sounds", ".sfx", 0}, {"Cameras", ".cam", "default.cam"},
                                          {"HeadPhysics", ".ini", 0}};
    Survey *sv = &run->sv;
    const char *shown = strstr(v->path, "Vehicles/");
    char dir[PATH_CAP], gen[96], lamps[1200], cams[900], tbc[160] = "", tbc_path[PATH_CAP] = "";
    int body, ok, ref_missing = 0, same, tbc_missing, k;
    run->n++;
    sv->car = run->n;
    sv->files = sv->files_missing = sv->tex = sv->tex_missing = sv->skin_missing = sv->paths_missing = 0;
    sv->mas_missing = sv->snd = sv->snd_missing = sv->snd_port = sv->snd_refused = sv->snd_long = sv->sfx_missing = 0;
    sv->logs = 0;
    sv_add(sv, "car %d [%s] %s", run->n, rfm->name, shown ? shown + 9 : v->path);
    for (k = 0; k < (int)(sizeof(keys) / sizeof(keys[0])); k++) sv_ref(sv, v->path, v, keys[k][0], keys[k][1], keys[k][2], &ref_missing);
    parent_of(v->path, dir, sizeof(dir));
    car_survey_livery(sv, v, dir);
    if (!spin_veh_graphics(v->path, gen, sizeof(gen))) gen[0] = 0;
    same = strcmp(dir, run->prev_dir) == 0 && strcasecmp(gen, run->prev_gen) == 0;
    if (!same) {
        spin_drop_bodies();
        car_survey_notes_clear(run);
    }
    str_copy(run->prev_dir, sizeof(run->prev_dir), dir);
    str_copy(run->prev_gen, sizeof(run->prev_gen), gen);
    body = car_survey_load(run, v, cams, sizeof(cams), &ok);
    if (same) sv_add(sv, "  model: the previous car's (the same folder and GEN: not read again)");
    sv_add(sv, "  model: body %d, GEN %s: %d files asked of its window (%d missing), %d textures (%d missing; no texel read)", body,
           gen[0] ? gen : "?", sv->files, sv->files_missing, sv->tex, sv->tex_missing);
    spin_survey_lamps(body, lamps, sizeof(lamps));
    sv_add(sv, "  lamps: %s", lamps);
    car_survey_tire_brand(v, dir, tbc, sizeof(tbc), tbc_path, sizeof(tbc_path));
    tbc_missing = tbc[0] && !tbc_path[0];
    sv_add(sv, "  physics: %s; TireBrand=%s -> %s", ok ? "read" : "UNREADABLE", tbc[0] ? tbc : "(none)",
           tbc[0] ? (tbc_path[0] ? tbc_path : "NOT IN THE SERIES' TBC FILES") : "-");
    if (tbc_missing) sv_miss(sv, "TireBrand", tbc);
    sv_add(sv, "  cams: %s", cams);
    car_survey_count(&run->counts, sv, ref_missing, body, ok, tbc_missing, lamps, cams);
    sv_add(sv, "  summary: VEH files missing %d, model %s, files missing %d, textures missing %d, livery missing %d, SearchPath missing %d, "
               "MASFile missing %d, physics %s, TBC %s, sfx %s, samples %d (missing %d, only the port's way %d, refused %d), "
               "long sfx lines %d, log lines %d",
           ref_missing, body > 0 ? "loaded" : "NOT LOADED", sv->files_missing, sv->tex_missing, sv->skin_missing, sv->paths_missing,
           sv->mas_missing, ok ? "read" : "UNREADABLE", tbc_missing ? "NOT FOUND" : "ok", sv->sfx_missing ? "NOT FOUND" : "found",
           sv->snd, sv->snd_missing, sv->snd_port, sv->snd_refused, sv->snd_long, sv->logs);
    fs_append(run->out_path, sv->buf, sv->n);
    sv->n = 0;
}

/* The current series, its archive and its cars set back as before the survey. */
static void car_survey_restore(void (*log)(const char *line)) {
    phys_defs_clear();
    rfm_set_current(current_rfm());
    modfs_select(current_rfm() ? current_rfm()->path : "", log, 0);
    spin_set_vehicles_dir(current_rfm() ? current_rfm()->vehicles_dir : "");
    content_filter(g_cat, current_rfm(), owned_test, 0);
    reset_tree();
}

/* The totals' block: the cars with each cause, then the names missing, the most frequent first. */
static void car_survey_totals(Survey *sv, const CarSurveyCounts *c, int n) {
    int i;
    sv_add(sv, "totals: %d cars; the cars with each cause:", n);
    sv_add(sv, "  a VEH file missing (HDVehicle, Graphics, Spinner, Upgrades, Cockpit, Sounds, Cameras, HeadPhysics) %d", c->veh_file_missing);
    sv_add(sv, "  no race model loaded %d", c->no_model);
    sv_add(sv, "  a file of the GEN's window missing %d (%ld of %ld asked)", c->window_file_missing, c->files_missing, c->files);
    sv_add(sv, "  a texture missing %d (%ld of %ld asked)", c->texture_missing, c->textures_missing, c->textures);
    sv_add(sv, "  the livery missing %d", c->livery_missing);
    sv_add(sv, "  a SearchPath folder missing %d, a MASFile missing %d", c->search_path_missing, c->mas_missing);
    sv_add(sv, "  no head lamp instance %d, no brake lamp instance %d, a lamp without its glow mesh %d", c->no_head_lamp, c->no_brake_lamp,
           c->no_glow);
    sv_add(sv, "  physics unreadable %d, the TireBrand not among the series' TBC %d", c->physics_unreadable, c->tbc_missing);
    sv_add(sv, "  the .cam or the cockpit file not found %d", c->cams_missing);
    sv_add(sv, "  the .sfx not found %d; a sample missing %d (%ld of %ld), found only the port's way %d (%ld), refused %d (%ld); an sfx line cut %d",
           c->sfx_missing, c->sample_missing, c->samples_missing, c->samples, c->sample_port_only, c->samples_port_only, c->sample_refused,
           c->samples_refused, c->sfx_cut);
    sv_add(sv, "  lines in the log while loading %d", c->logged);
    if (sv->nmiss) {
        qsort(sv->miss, (size_t)sv->nmiss, sizeof(SvCount), sv_count_order);
        sv_add(sv, "missing, by the number of cars (%d names):", sv->nmiss);
        for (i = 0; i < sv->nmiss; i++) sv_add(sv, "  %d cars: %s", sv->miss[i].cars, sv->miss[i].name);
    }
}

/* The race models' censuses: the cars with each cause, and its meshes or parts over all the cars. */
static void car_survey_part_totals(CarSurveyRun *run) {
    int k;
    sv_add(&run->sv, "parts totals: the race models' meshes (spin_parts_end, at 5 m), the cars with each cause:");
    for (k = 0; k < PART_ITEMS; k++) {
        if (k == 0 || k == 11 || k == 12) continue; /* (the showroom's files and the pack's textures: partsurvey's) */
        sv_add(&run->sv, "  %s: %d cars, %ld", k_part_cause[k], run->part_cars[k], run->part_items[k]);
    }
}

void apps_car_survey(void (*log)(const char *line), const char *only) {
    char line[1600];
    signed char *best;
    CarSurveyRun run;
    const CarSurveyCounts *c = &run.counts;
    int i, r;
    uint64_t t0 = thread_now_us();
    if (!g_cat || g_cat->vehicle_count <= 0) {
        log("carsurvey: no catalog");
        return;
    }
    memset(&run, 0, sizeof(run));
    run.was_log = g_log_fn;
    best = malloc((size_t)g_cat->vehicle_count);
    run.car = malloc((size_t)phys_state_bytes());
    if (!best || !run.car || g_rfms.count > 127) {
        free(best);
        free(run.car);
        log("carsurvey: no memory");
        return;
    }
    snprintf(run.out_path, sizeof(run.out_path), "%s/carsurvey.txt", plat_port_dir());
    fs_remove(run.out_path);
    deepest_series_of_cars(best);
    g_sv = &run.sv;
    for (r = 0; r < g_rfms.count; r++) {
        const Rfm *rfm = &g_rfms.items[r];
        rfm_set_current(rfm);
        /* The series' archive, as when the game opens this series. */
        modfs_select(rfm->path, log, 0);
        spin_set_vehicles_dir(rfm->vehicles_dir);
        content_filter(g_cat, rfm, owned_test, 0);
        for (i = 0; i < g_cat->vehicle_count; i++) {
            const CatalogItem *v = &g_cat->vehicles[i];
            if (best[i] != r) continue;
            if (only && only[0] && !str_contains_ci(v->path, only)) continue;
            car_survey_one(&run, rfm, v);
        }
        spin_drop_bodies();
        car_survey_notes_clear(&run);
        run.prev_dir[0] = 0;
    }
    g_sv = 0;
    car_survey_restore(log);
    car_survey_totals(&run.sv, c, run.n);
    car_survey_part_totals(&run);
    fs_append(run.out_path, run.sv.buf, run.sv.n);
    for (i = 0; i < run.sv.nmiss; i++) free(run.sv.miss[i].name);
    free(run.sv.miss);
    free(run.sv.buf);
    free(run.notes);
    free(g_part_lines.buf);
    memset(&g_part_lines, 0, sizeof(g_part_lines));
    free(best);
    free(run.car);
    snprintf(line, sizeof(line),
             "carsurvey done: %d cars in %s; VEH file missing %d, no model %d, window file missing %d, texture missing %d, livery %d, SearchPath %d, "
             "MASFile %d, no head lamp %d, no glow %d, physics %d, TBC %d, cams %d, sfx %d, sample missing %d, port-only %d, refused %d, "
             "cut %d; %u s",
             run.n, run.out_path, c->veh_file_missing, c->no_model, c->window_file_missing, c->texture_missing, c->livery_missing,
             c->search_path_missing, c->mas_missing, c->no_head_lamp, c->no_glow, c->physics_unreadable, c->tbc_missing, c->cams_missing,
             c->sfx_missing, c->sample_missing, c->sample_port_only, c->sample_refused, c->sfx_cut,
             (unsigned)((thread_now_us() - t0) / 1000000u));
    log(line);
}

/* ---- port tool "soundsurvey" (autotest.txt; "soundsurvey=PART": only the VEH whose path holds PART; with "soundall"
   every VEH the current series accepts, under it, instead of each under the series that takes it with the deepest
   VehiclesDir) ----
   The sounds of every accepted VEH as a session's load reads them (sound_survey: no sample read), the series' archive
   chosen (modfs_select) as when the game opens it: the .sfx, the default.sfx, then each sample of both views with its
   gain, the step of the reading that named it (default.sfx, the car's .sfx, an upgrade's SFX= line) and where it is
   found (the game's way, only the port's, nowhere, or a file audio_probe refuses), for the player's car (P: the
   player's levels, none installed) and for an AI (A: its AIUpgradeClass), the AI's lines only when they differ. A block
   a car in <port folder>/soundsurvey.txt, then the totals (tools/soundsurvey_diff.py compares two runs). */

typedef struct SsCount {
    long named, game, port, missing, refused, origin[3];
} SsCount;

typedef struct SsCar {
    Survey *sv;
    char *buf;
    size_t n, cap;
    SsCount c;
    int sfx_missing;
} SsCar;

static void ss_put(SsCar *s, const char *line) {
    size_t k = strlen(line);
    if (s->n + k + 3 > s->cap) {
        s->cap = (s->n + k + 3) * 2;
        s->buf = xrealloc(s->buf, s->cap);
    }
    memcpy(s->buf + s->n, line, k);
    s->n += k;
    s->buf[s->n++] = '\r';
    s->buf[s->n++] = '\n';
    s->buf[s->n] = 0;
}

static void ss_note(void *ctx, const SoundSurveyItem *it) {
    SsCar *s = ctx;
    char line[700];
    if (it->kind == SOUND_SURVEY_BANK) {
        s->sfx_missing = !it->where;
        snprintf(line, sizeof(line), "sfx: Sounds=%s -> %s", it->name, it->where ? it->where : "NOT FOUND");
        ss_put(s, line);
        return;
    }
    if (it->kind == SOUND_SURVEY_DEFAULTS) {
        snprintf(line, sizeof(line), "default.sfx: %s", it->where ? it->where : "none");
        ss_put(s, line);
        return;
    }
    if (it->kind == SOUND_SURVEY_UPGRADES) {
        snprintf(line, sizeof(line), "upgrades: %s SFX= lines (%s)", it->name, it->why);
        ss_put(s, line);
        return;
    }
    if (it->kind == SOUND_SURVEY_LONG) {
        snprintf(line, sizeof(line), "long: %s=%s", it->name, it->why);
        ss_put(s, line);
        return;
    }
    s->c.named++;
    s->c.origin[it->origin[0] == 'u' ? 2 : it->origin[0] == 's' ? 1 : 0]++;
    if (it->kind == SOUND_SURVEY_MISSING) {
        s->c.missing++;
        snprintf(line, sizeof(line), "%s: %s x%.2f [%s] MISSING", it->slot, it->name, (double)it->gain, it->origin);
    } else if (it->why) {
        s->c.refused++;
        snprintf(line, sizeof(line), "%s: %s x%.2f [%s] REFUSED %s (%s)", it->slot, it->name, (double)it->gain, it->origin, it->why, it->where);
    } else if (it->kind == SOUND_SURVEY_PORT) {
        s->c.port++;
        snprintf(line, sizeof(line), "%s: %s x%.2f [%s] port %s", it->slot, it->name, (double)it->gain, it->origin, it->where);
    } else {
        s->c.game++;
        snprintf(line, sizeof(line), "%s: %s x%.2f [%s] game", it->slot, it->name, (double)it->gain, it->origin);
    }
    ss_put(s, line);
}

static void ss_total(Survey *sv, const char *who, const SsCount *c) {
    sv_add(sv, "  %s: %ld samples named (by default.sfx %ld, by the car's .sfx %ld, by an upgrade's SFX= line %ld): found the game's way %ld, "
               "only the port's way %ld, missing %ld, refused %ld",
           who, c->named, c->origin[0], c->origin[1], c->origin[2], c->game, c->port, c->missing, c->refused);
}

static void ss_add(SsCount *t, const SsCount *c) {
    int k;
    t->named += c->named;
    t->game += c->game;
    t->port += c->port;
    t->missing += c->missing;
    t->refused += c->refused;
    for (k = 0; k < 3; k++) t->origin[k] += c->origin[k];
}

void apps_sound_survey(void (*log)(const char *line), const char *only, int all) {
    char line[700], out_path[PATH_CAP];
    signed char *best;
    Survey sv;
    SsCar p, a;
    SsCount tp, ta;
    int i, r, n = 0, c_sfx = 0, c_diff = 0, c_miss = 0, c_ref = 0, c_port = 0;
    uint64_t t0 = thread_now_us();
    if (!g_cat || g_cat->vehicle_count <= 0) {
        log("soundsurvey: no catalog");
        return;
    }
    best = malloc((size_t)g_cat->vehicle_count);
    if (!best || g_rfms.count > 127) {
        free(best);
        log("soundsurvey: no memory");
        return;
    }
    memset(&sv, 0, sizeof(sv));
    memset(&p, 0, sizeof(p));
    memset(&a, 0, sizeof(a));
    memset(&tp, 0, sizeof(tp));
    memset(&ta, 0, sizeof(ta));
    snprintf(out_path, sizeof(out_path), "%s/soundsurvey.txt", plat_port_dir());
    fs_remove(out_path);
    memset(best, -1, (size_t)g_cat->vehicle_count);
    for (r = 0; r < g_rfms.count; r++) {
        if (all && &g_rfms.items[r] != current_rfm()) continue;
        rfm_set_current(&g_rfms.items[r]);
        content_filter(g_cat, &g_rfms.items[r], owned_test, 0);
        for (i = 0; i < g_cat->vehicle_count; i++) {
            if (!content_vehicle_accepted(&g_cat->vehicles[i])) continue;
            if (best[i] < 0 || strlen(g_rfms.items[r].vehicles_dir) > strlen(g_rfms.items[(int)best[i]].vehicles_dir)) best[i] = (signed char)r;
        }
    }
    for (r = 0; r < g_rfms.count; r++) {
        const Rfm *rfm = &g_rfms.items[r];
        int any = 0;
        for (i = 0; i < g_cat->vehicle_count && !any; i++) any = best[i] == r;
        if (!any) continue;
        rfm_set_current(rfm);
        /* The series' archive, as when the game opens this series. */
        modfs_select(rfm->path, log, 0);
        spin_set_vehicles_dir(rfm->vehicles_dir);
        content_filter(g_cat, rfm, owned_test, 0);
        for (i = 0; i < g_cat->vehicle_count; i++) {
            const CatalogItem *v = &g_cat->vehicles[i];
            const char *shown = strstr(v->path, "Vehicles/");
            if (best[i] != r) continue;
            if (only && only[0] && !str_contains_ci(v->path, only)) continue;
            n++;
            p.n = a.n = 0;
            memset(&p.c, 0, sizeof(p.c));
            memset(&a.c, 0, sizeof(a.c));
            sound_survey(g_game_root, v->path, 0, ss_note, &p);
            sound_survey(g_game_root, v->path, 1, ss_note, &a);
            sv_add(&sv, "car %d [%s] %s", n, rfm->name, shown ? shown + 9 : v->path);
            {
                /* The player's lines, then the AI's when they differ. */
                const char *q = p.buf ? p.buf : "";
                while (*q) {
                    const char *e = strstr(q, "\r\n");
                    size_t k = e ? (size_t)(e - q) : strlen(q);
                    sv_add(&sv, "  P %.*s", (int)k, q);
                    q += k + (e ? 2 : 0);
                }
                if (p.n != a.n || (p.n && memcmp(p.buf, a.buf, p.n) != 0)) {
                    q = a.buf ? a.buf : "";
                    c_diff++;
                    while (*q) {
                        const char *e = strstr(q, "\r\n");
                        size_t k = e ? (size_t)(e - q) : strlen(q);
                        sv_add(&sv, "  A %.*s", (int)k, q);
                        q += k + (e ? 2 : 0);
                    }
                } else {
                    sv_add(&sv, "  A as P");
                }
            }
            c_sfx += p.sfx_missing;
            c_miss += p.c.missing + a.c.missing > 0;
            c_ref += p.c.refused + a.c.refused > 0;
            c_port += p.c.port + a.c.port > 0;
            ss_add(&tp, &p.c);
            ss_add(&ta, &a.c);
            if (sv.n > (1u << 20)) {
                fs_append(out_path, sv.buf, sv.n);
                sv.n = 0;
            }
        }
    }
    rfm_set_current(current_rfm());
    modfs_select(current_rfm() ? current_rfm()->path : "", log, 0);
    spin_set_vehicles_dir(current_rfm() ? current_rfm()->vehicles_dir : "");
    content_filter(g_cat, current_rfm(), owned_test, 0);
    reset_tree();
    sv_add(&sv, "totals: %d cars%s; the .sfx not found %d; the AI's sounds differ from the player's %d; a sample missing %d, refused %d, found only "
                "the port's way %d",
           n, all ? " (the current series alone)" : "", c_sfx, c_diff, c_miss, c_ref, c_port);
    ss_total(&sv, "player", &tp);
    ss_total(&sv, "AI", &ta);
    fs_append(out_path, sv.buf, sv.n);
    free(sv.buf);
    free(p.buf);
    free(a.buf);
    free(best);
    snprintf(line, sizeof(line), "soundsurvey done: %d cars in %s; .sfx not found %d, AI differs %d, a sample missing %d, refused %d, port-only %d; %u s",
             n, out_path, c_sfx, c_diff, c_miss, c_ref, c_port, (unsigned)((thread_now_us() - t0) / 1000000u));
    log(line);
}

/* ---- port tool "upsurvey" (autotest.txt; "upsurvey=PART": only the VEH whose path holds PART) ----
   Every accepted VEH under the series that takes it with the deepest VehiclesDir (as soundsurvey), the series' archive
   chosen: its HDV merged with its upgrade levels as a session's load merges it, for the player's car (P: the player's
   levels, none installed) and an AI (A: its AIUpgradeClass), without a track: the upgrade types read and their levels,
   the HDV= lines added, the mass, the largest power and torque, the tyres and the engine, a hash of the merged text. A
   car a block in <port folder>/upsurvey.txt; tools/upsurvey_diff.py compares two runs. */
static void us_line(Survey *sv, const char *who, const PhysUpSurvey *u, int ok) {
    if (!ok) {
        sv_add(sv, "  %s HDV not read", who);
        return;
    }
    sv_add(sv, "  %s hash=%08x lines=%d mass=%.1f power=%.1fkW@%.0f torque=%.1fNm@%.0f tyres=%s engine=%s types=%d %s", who, u->hash, u->lines,
           (double)u->mass, u->power / 1000.0, u->power_at * 9.549296585513721, u->torque, u->torque_at * 9.549296585513721, u->tyres,
           u->engine, u->types, u->levels);
}

void apps_upgrade_survey(void (*log)(const char *line), const char *only) {
    static PhysUpSurvey up, ua;
    char line[700], out_path[PATH_CAP];
    signed char *best;
    Survey sv;
    int i, r, n = 0, diff = 0;
    uint64_t t0 = thread_now_us();
    if (!g_cat || g_cat->vehicle_count <= 0) {
        log("upsurvey: no catalog");
        return;
    }
    best = malloc((size_t)g_cat->vehicle_count);
    if (!best || g_rfms.count > 127) {
        free(best);
        log("upsurvey: no memory");
        return;
    }
    memset(&sv, 0, sizeof(sv));
    snprintf(out_path, sizeof(out_path), "%s/upsurvey.txt", plat_port_dir());
    fs_remove(out_path);
    deepest_series_of_cars(best);
    /* No track, no installed level. */
    phys_set_track("");
    phys_set_upgrades(0, 0, 0);
    for (r = 0; r < g_rfms.count; r++) {
        const Rfm *rfm = &g_rfms.items[r];
        int any = 0;
        for (i = 0; i < g_cat->vehicle_count && !any; i++) any = best[i] == r;
        if (!any) continue;
        rfm_set_current(rfm);
        modfs_select(rfm->path, log, 0);
        spin_set_vehicles_dir(rfm->vehicles_dir);
        content_filter(g_cat, rfm, owned_test, 0);
        for (i = 0; i < g_cat->vehicle_count; i++) {
            const CatalogItem *v = &g_cat->vehicles[i];
            const char *shown = strstr(v->path, "Vehicles/");
            int okp, oka;
            if (best[i] != r) continue;
            if (only && only[0] && !str_contains_ci(v->path, only)) continue;
            n++;
            okp = phys_up_survey(v->path, 0, &up);
            oka = phys_up_survey(v->path, 1, &ua);
            sv_add(&sv, "car %d [%s] %s", n, rfm->name, shown ? shown + 9 : v->path);
            us_line(&sv, "P", &up, okp);
            if (okp != oka || up.hash != ua.hash || strcmp(up.levels, ua.levels) != 0) {
                us_line(&sv, "A", &ua, oka);
                diff++;
            } else {
                sv_add(&sv, "  A as P");
            }
            if (sv.n > (1u << 20)) {
                fs_append(out_path, sv.buf, sv.n);
                sv.n = 0;
            }
        }
    }
    rfm_set_current(current_rfm());
    modfs_select(current_rfm() ? current_rfm()->path : "", log, 0);
    spin_set_vehicles_dir(current_rfm() ? current_rfm()->vehicles_dir : "");
    content_filter(g_cat, current_rfm(), owned_test, 0);
    reset_tree();
    sv_add(&sv, "totals: %d cars; the AI's merged HDV differs from the player's %d", n, diff);
    fs_append(out_path, sv.buf, sv.n);
    free(sv.buf);
    free(best);
    snprintf(line, sizeof(line), "upsurvey done: %d cars in %s; AI differs %d; %u s", n, out_path, diff, (unsigned)((thread_now_us() - t0) / 1000000u));
    log(line);
}

/* ---- port tool "tracksurvey" (autotest.txt; "tracksurvey=PART": only the tracks whose GDB path holds PART,
   "PART1+PART2" any of them, "-PART" none that holds it) ----
   Every track of the catalogue loaded as a session loads it (track_load, without a car), under its own archive's series
   when it takes it, else the first series that does (its archive chosen, as the player would choose the series; a track
   no series takes, under none), at the
   profile's Track Detail: what the scene's reading made of it (track.h, track_survey_write) in
   <port folder>/tracksurvey/<n>.txt, a line a track in <port folder>/tracksurvey.txt; tools/tracksurvey_diff.py
   compares two runs and makes the table of the anomalies. */
static void ts_out(void *ctx, const char *line) {
    sv_add((Survey *)ctx, "%s", line);
}

static void ts_track(void (*log)(const char *line), const CatalogItem *t, const Rfm *rfm, int n, const char *dir, const char *sum_path) {
    Survey sv;
    TrackSurveyCounts c;
    char path[PATH_CAP], line[900];
    uint64_t t0 = thread_now_us();
    int ok;
    memset(&sv, 0, sizeof(sv));
    snprintf(path, sizeof(path), "%s/%03d.txt", dir, n);
    fs_remove(path);
    track_survey_begin(1);
    ok = track_load(t->path, 0, 0);
    sv_add(&sv, "track %d %s [series %s, %s] Track Detail %d: %s", n, t->path, rfm ? rfm->name : "none", modfs_selected()[0] ? modfs_selected() : "no archive chosen",
           (int)settings_value("Track Detail", 2), ok ? "loaded" : track_status());
    memset(&c, 0, sizeof(c));
    if (ok) track_survey_write(ts_out, &sv, &c);
    fs_append(path, sv.buf, sv.n);
    free(sv.buf);
    snprintf(line, sizeof(line),
             "track %03d %s [%s] %s: inst %d lines %d absent-files %d read %d loaded %d absent %d unread %d empty %d windows-missing %d maps %d maps-missing %d maps-unread %d "
             "coll %d nodraw P/Q/W/R %d/%d/%d/%d why scn/session/trigger/unloaded/far-lod/other %d/%d/%d/%d/%d/%d places %d no-ground %d "
             "under-ground %d in-walls %d on-objects %d off-path %d path-points %d (%u ms)\r\n",
             n, t->path, rfm ? rfm->name : "none", ok ? "loaded" : "NOT LOADED", c.instances, c.mesh_lines, c.lines_absent, c.read, c.loaded,
             c.absent, c.unread, c.empty, c.windows_missing, c.maps, c.maps_missing, c.maps_unread, c.coll_insts, c.nodraw[0], c.nodraw[1], c.nodraw[2], c.nodraw[3],
             c.nodraw_why[0], c.nodraw_why[1], c.nodraw_why[2], c.nodraw_why[3], c.nodraw_why[4], c.nodraw_why[5], c.places, c.no_ground,
             c.under_ground, c.in_walls, c.on_objects, c.off_path, c.path_points, (unsigned)((thread_now_us() - t0) / 1000u));
    fs_append(sum_path, line, strlen(line));
    track_survey_begin(0);
    track_unload();
    line[strlen(line) - 2] = 0;
    log(line);
}

void apps_track_survey(void (*log)(const char *line), const char *only) {
    char dir[PATH_CAP], sum_path[PATH_CAP], line[300];
    unsigned char *done;
    int i, r, n = 0;
    uint64_t t0 = thread_now_us();
    if (!g_cat || g_cat->track_count <= 0) {
        log("tracksurvey: no catalog");
        return;
    }
    done = calloc((size_t)g_cat->track_count, 1);
    if (!done) {
        log("tracksurvey: no memory");
        return;
    }
    snprintf(dir, sizeof(dir), "%s/tracksurvey", plat_port_dir());
    plat_mkdir(dir);
    snprintf(sum_path, sizeof(sum_path), "%s/tracksurvey.txt", plat_port_dir());
    fs_remove(sum_path);
    /* Pass 0: the series of the track's own archive (a mod's series for its tracks); pass 1: any series that takes it;
       then none. */
    for (r = 0; r <= 2 * g_rfms.count; r++) {
        const Rfm *rfm = r < 2 * g_rfms.count ? &g_rfms.items[r % g_rfms.count] : 0;
        char rarc[256] = "";
        if (rfm) modfs_archive_of(rfm->path, rarc, sizeof(rarc));
        if (rfm && r < g_rfms.count && !rarc[0]) continue;
        rfm_set_current(rfm);
        modfs_select(rfm ? rfm->path : "", log, 0);
        if (rfm) content_filter(g_cat, rfm, owned_test, 0);
        for (i = 0; i < g_cat->track_count; i++) {
            const CatalogItem *t = &g_cat->tracks[i];
            int k, seen = !rfm;
            if (done[i]) continue;
            if (rfm && r < g_rfms.count) {
                char tarc[256];
                if (!modfs_archive_of(t->path, tarc, sizeof(tarc)) || strcasecmp(tarc, rarc) != 0) continue;
            }
            for (k = 0; rfm && k < g_cat->visible_track_count && !seen; k++) seen = g_cat->visible_tracks[k] == i;
            if (!seen) continue;
            done[i] = 1;
            if (only && only[0]) {
                /* PART, or PART1+PART2+...: any of them; -PART: none that holds it. */
                char part[64];
                const char *p = only;
                int hit = 0, any = 0, out = 0;
                while (*p) {
                    size_t k2 = 0;
                    while (*p && *p != '+' && k2 + 1 < sizeof(part)) part[k2++] = *p++;
                    part[k2] = 0;
                    if (*p == '+') p++;
                    if (part[0] == '-') out |= part[1] && str_contains_ci(t->path, part + 1);
                    else if (part[0]) any = 1, hit |= str_contains_ci(t->path, part);
                }
                if ((any && !hit) || out) continue;
            }
            ts_track(log, t, rfm, ++n, dir, sum_path);
        }
    }
    rfm_set_current(current_rfm());
    modfs_select(current_rfm() ? current_rfm()->path : "", log, 0);
    content_filter(g_cat, current_rfm(), owned_test, 0);
    reset_tree();
    free(done);
    snprintf(line, sizeof(line), "tracksurvey done: %d tracks in %s; %u s", n, sum_path, (unsigned)((thread_now_us() - t0) / 1000000u));
    log(line);
}

/* matsurvey's file, <port dir>/matsurvey.txt, emptied at the survey's start. */
static int g_survey_fd = -1;

static void survey_write(const char *line) {
    if (g_survey_fd < 0) return;
    plat_write(g_survey_fd, line, strlen(line));
    plat_write(g_survey_fd, "\n", 1);
}

/* The survey's state: one car a call (a frame of the menus, so that the renderer gives back what a car's model held
   before the next one loads). */
static struct {
    int on, at, n, loaded;
    int cars_reason[8], mats_reason[8];
    int cars_below, cars_missing, cars_unread, cars_empty, cars_unbound, cars_registry, cars_clean;
    int mats, mats_below, maps_missing, maps_unread, stages_empty, stages_unbound, registry;
    int cars_flat, cubes_flat;            /* cube stages whose file is a picture, not a cube map */
    int cars_dds, cubes_dds;              /* cube stages whose file is a DDS that is not a cube map (filled) */
    int cars_c2d, cubes_2d;               /* cube stages whose name's texture is 2D (sampled as Direct3D samples it) */
    int cars_fc, flats_cube;              /* 2D stages whose name's texture is a cube */
    int cars_pose, pose_moved, pose_most; /* meshes laid out in their instance's pose; the largest move (mm) */
    char pose_most_car[96];
    int cars_pose_race, pose_moved_race, pose_most_race; /* the same for the race models ("matrace") */
    char pose_most_race_car[96];
    int wheel_none, wheel_on, wheel_off; /* race models: no WHEEL instance, drawn in the cockpit's view, not drawn there */
    char wheel_off_car[96];
    int room_dyn, room_dyn_self, room_other, room_other_self; /* the showroom's car shadow by its word, with own receivers */
    /* "matrain": the race models' rain on the cars (spin_rain_report): the cars and the materials of each cause */
    int rn_made, rn_none_cars, rn_none_mats, rn_mod_cars, rn_mod_mats, rn_unlit_cars, rn_unlit_mats;
    int rn_up_cars, rn_up_parts, rn_glass_cars, rn_glass_parts, rn_glassmod_cars, rn_noglass_cars, rn_open, rn_closed;
    float rn_up_area;
    uint64_t t0;
} g_msv;

/* "matrace" (with matsurvey): each car's race model loaded after its showroom model, for its meshes' poses. */
static int g_msv_race;

void apps_material_survey_race(int on) {
    g_msv_race = on;
}

/* "matrain" (with matsurvey): each race model's rain on the cars (spin_rain_report); 2 ("matrainonly"): that alone,
   the showroom's model not loaded (half the time over a big series). */
static int g_msv_rain, g_msv_rain_only;
/* "matfrom=N" (with matsurvey): the series' accepted cars before the N-th left out (a survey cut short, taken up again) */
static int g_msv_from;

void apps_material_survey_rain(int on) {
    g_msv_rain = on != 0;
    g_msv_rain_only = on == 2;
}

void apps_material_survey_from(int n) {
    g_msv_from = n;
}

/* matsurvey's start: its file emptied, the current series' cars accepted, its first line. */
static void matsurvey_start(const Rfm *rfm, const char *only) {
    char line[700], path[PATH_CAP];
    memset(&g_msv, 0, sizeof(g_msv));
    g_msv.on = 1;
    g_msv.t0 = thread_now_us();
    snprintf(path, sizeof(path), "%s/matsurvey.txt", plat_port_dir());
    g_survey_fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    spin_set_vehicles_dir(rfm->vehicles_dir);
    content_filter(g_cat, rfm, owned_test, 0);
    snprintf(line, sizeof(line), "matsurvey: series %s, each accepted car loaded as the showroom loads it%s%s", rfm->name,
             only && only[0] ? ", those whose path holds " : "", only && only[0] ? only : "");
    survey_write(line);
}

/* The showroom model's counts (sv; ok: loaded) added to the survey's. */
static void matsurvey_count_showroom(const SpinSurvey *sv, int ok, const char *car) {
    int b, clean = 1;
    g_msv.loaded += ok != 0;
    g_msv.mats += sv->materials;
    g_msv.mats_below += sv->below;
    g_msv.maps_missing += sv->maps_missing;
    g_msv.maps_unread += sv->maps_unread;
    g_msv.stages_empty += sv->stages_empty;
    g_msv.stages_unbound += sv->stages_unbound;
    g_msv.registry += sv->registry;
    for (b = 0; b < 8; b++) {
        g_msv.mats_reason[b] += sv->reason_mats[b];
        g_msv.cars_reason[b] += sv->reason_mats[b] > 0;
        if (sv->reason_mats[b]) clean = 0;
    }
    g_msv.cars_below += sv->below > 0;
    g_msv.cars_missing += sv->maps_missing > 0;
    g_msv.cars_unread += sv->maps_unread > 0;
    g_msv.cars_empty += sv->stages_empty > 0;
    g_msv.cars_unbound += sv->stages_unbound > 0;
    g_msv.cars_registry += sv->registry > 0;
    g_msv.cars_flat += sv->cubes_flat > 0;
    g_msv.cubes_flat += sv->cubes_flat;
    g_msv.cars_dds += sv->cubes_dds > 0;
    g_msv.cubes_dds += sv->cubes_dds;
    g_msv.cars_c2d += sv->cubes_2d > 0;
    g_msv.cubes_2d += sv->cubes_2d;
    g_msv.cars_fc += sv->flats_cube > 0;
    g_msv.flats_cube += sv->flats_cube;
    g_msv.cars_pose += sv->pose_moved > 0;
    g_msv.pose_moved += sv->pose_moved;
    if (sv->pose_most_mm > g_msv.pose_most) {
        g_msv.pose_most = sv->pose_most_mm;
        str_copy(g_msv.pose_most_car, sizeof(g_msv.pose_most_car), car);
    }
    g_msv.room_dyn += sv->room_word == 1;
    g_msv.room_dyn_self += sv->room_word == 1 && sv->room_self > 0;
    g_msv.room_other += sv->room_word == 2;
    g_msv.room_other_self += sv->room_word == 2 && sv->room_self > 0;
    if (sv->maps_missing || sv->maps_unread || sv->stages_empty || sv->stages_unbound || sv->registry || sv->cubes_flat || !ok) clean = 0;
    g_msv.cars_clean += clean;
}

/* "matrain": a race model's rain on the cars (rs) added to the survey's counts. */
static void matsurvey_count_rain(const SpinRainSurvey *rs) {
    if (!rs->made) return;
    g_msv.rn_made++;
    g_msv.rn_none_cars += rs->none_mats > 0;
    g_msv.rn_none_mats += rs->none_mats;
    g_msv.rn_mod_cars += rs->over_mod_mats > 0;
    g_msv.rn_mod_mats += rs->over_mod_mats;
    g_msv.rn_unlit_cars += rs->over_unlit_mats > 0;
    g_msv.rn_unlit_mats += rs->over_unlit_mats;
    g_msv.rn_up_cars += rs->dry_up_parts > 0;
    g_msv.rn_up_parts += rs->dry_up_parts;
    g_msv.rn_up_area += rs->dry_up_area;
    g_msv.rn_glass_cars += rs->glass_parts > rs->glass_water;
    g_msv.rn_glass_parts += rs->glass_parts - rs->glass_water;
    g_msv.rn_glassmod_cars += rs->glass_mod > 0;
    g_msv.rn_noglass_cars += !rs->open && !rs->glass_model;
    g_msv.rn_open += rs->open;
    g_msv.rn_closed += !rs->open;
}

/* "matrace": the car's race model (its Graphics GEN), loaded as the session loads it: the meshes laid out in their
   instance's pose (spin_load.c gen_poses), its rain with "matrain", its steering wheel. */
static void matsurvey_race_model(const CatalogItem *v, const char *car) {
    char label[PATH_CAP + 16];
    int most = 0, moved;
    snprintf(label, sizeof(label), "%s (race model)", car);
    spin_rain_survey(g_msv_rain);
    spin_race_model(v->path, 0, 0);
    spin_rain_survey(0);
    if (g_msv_rain) {
        SpinRainSurvey rs;
        spin_rain_report(survey_write, label, &rs);
        matsurvey_count_rain(&rs);
    }
    moved = spin_pose_report(survey_write, label, &most);
    g_msv.cars_pose_race += moved > 0;
    g_msv.pose_moved_race += moved;
    if (moved && most > g_msv.pose_most_race) {
        g_msv.pose_most_race = most;
        str_copy(g_msv.pose_most_race_car, sizeof(g_msv.pose_most_race_car), car);
    }
    switch (spin_wheel_report(survey_write, label)) {
    case 0: g_msv.wheel_none++; break;
    case 1: g_msv.wheel_on++; break;
    default:
        if (!g_msv.wheel_off++) str_copy(g_msv.wheel_off_car, sizeof(g_msv.wheel_off_car), car);
        break;
    }
}

/* One car of matsurvey: its showroom model (unless "matrainonly"), its race model with "matrace", its line. */
static void matsurvey_car(const CatalogItem *v) {
    const char *shown = strstr(v->path, "Vehicles/");
    const char *car = shown ? shown + 9 : v->path;
    char line[700];
    SpinSurvey sv;
    int ok;
    snprintf(line, sizeof(line), "matsurvey %d %s:", g_msv.n, car);
    if (g_msv_rain_only) {
        /* "matrainonly": the race model's rain alone, the showroom's model not loaded */
        memset(&sv, 0, sizeof(sv));
        ok = 1;
        survey_write(line);
    } else {
        spin_survey_begin();
        ok = spin_sync(v->path, 0, 0);
        survey_write(line);
        spin_survey_end(survey_write, car, &sv);
    }
    matsurvey_count_showroom(&sv, ok, car);
    if (g_msv_race) matsurvey_race_model(v, car);
    snprintf(line, sizeof(line),
             "matsurvey %d %s: %s, %d materials, %d below their level, %d without a program, %d maps not found, %d maps found "
             "and not read, %d stages without their map, %d stages no sampler reads, %d drawn with an earlier GMT's definition",
             g_msv.n, car, ok ? "loaded" : "NOT LOADED", sv.materials, sv.below, sv.basic, sv.maps_missing, sv.maps_unread,
             sv.stages_empty, sv.stages_unbound, sv.registry);
    survey_write(line);
}

/* A line of matsurvey's report: into its file and the log. */
static void matsurvey_say(void (*log)(const char *line), const char *line) {
    survey_write(line);
    log(line);
}

/* The report's causes of the showroom models: the totals, each cause of a material drawn without its program, the
   maps and stages, the cube maps and the shadow, the poses. */
static void matsurvey_report_showroom(void (*log)(const char *line), const Rfm *rfm) {
    static const char *const k_reason[8] = {"a shader name with no GFX block", "a block the game does not create (ShaderLevel)",
                                            "a mod shader's .VSH or .PSH not found", "a mod shader in assembler not translated",
                                            "a mod shader the compiler refuses", "a port family's program not made",
                                            "drawn without a program", "File=asm / File=hlsl"};
    char line[700];
    int b;
    snprintf(line, sizeof(line), "matsurvey done: %d cars (%d loaded) of series %s, %d materials, %u s; cars without any of the causes below: %d",
             g_msv.n, g_msv.loaded, rfm->name, g_msv.mats, (unsigned)((thread_now_us() - g_msv.t0) / 1000000u), g_msv.cars_clean);
    matsurvey_say(log, line);
    for (b = 0; b < 8; b++) {
        snprintf(line, sizeof(line), "matsurvey cause: %s: %d cars, %d materials", k_reason[b], g_msv.cars_reason[b], g_msv.mats_reason[b]);
        matsurvey_say(log, line);
    }
    snprintf(line, sizeof(line),
             "matsurvey cause: materials drawn below their level: %d cars, %d materials; maps not found: %d cars, %d maps; maps found and "
             "not read: %d cars, %d maps; stages without their map: %d cars, %d stages; stages of a mod program no sampler reads: %d cars, "
             "%d stages; drawn with an earlier GMT's definition: %d cars, %d materials",
             g_msv.cars_below, g_msv.mats_below, g_msv.cars_missing, g_msv.maps_missing, g_msv.cars_unread, g_msv.maps_unread, g_msv.cars_empty,
             g_msv.stages_empty, g_msv.cars_unbound, g_msv.stages_unbound, g_msv.cars_registry, g_msv.registry);
    matsurvey_say(log, line);
    snprintf(line, sizeof(line),
             "matsurvey cause: cube stages whose file is a picture, not a cube map: %d cars, %d stages; a DDS that is not a cube map "
             "(the game's filled cube): %d cars, %d stages; showroom shadow written DYNAMIC: %d cars (%d with own receiving parts, "
             "which take it); written TRUE / STATIC: %d cars, no shadow on the floor (%d with own receiving parts, which do not take it)",
             g_msv.cars_flat, g_msv.cubes_flat, g_msv.cars_dds, g_msv.cubes_dds, g_msv.room_dyn, g_msv.room_dyn_self, g_msv.room_other,
             g_msv.room_other_self);
    matsurvey_say(log, line);
    snprintf(line, sizeof(line),
             "matsurvey cause: cube stages whose name's texture a 2D stage made first (sampled as Direct3D samples it): %d cars, %d stages; "
             "2D stages whose name's texture a cube stage made first: %d cars, %d stages; meshes laid out in their instance's pose: %d "
             "cars, %d meshes, the largest move %.3f m (%s)",
             g_msv.cars_c2d, g_msv.cubes_2d, g_msv.cars_fc, g_msv.flats_cube, g_msv.cars_pose, g_msv.pose_moved, g_msv.pose_most / 1000.0f,
             g_msv.pose_most_car);
    matsurvey_say(log, line);
}

/* The report's lines of "matrace" (the race models' poses and steering wheels) and "matrain" (their rain). */
static void matsurvey_report_race(void (*log)(const char *line)) {
    char line[700];
    if (g_msv_race) {
        snprintf(line, sizeof(line), "matsurvey cause: race models, meshes laid out in their instance's pose: %d cars, %d meshes, the largest move %.3f m (%s)",
                 g_msv.cars_pose_race, g_msv.pose_moved_race, g_msv.pose_most_race / 1000.0f, g_msv.pose_most_race_car);
        matsurvey_say(log, line);
        snprintf(line, sizeof(line),
                 "matsurvey cause: race models, the steering wheel (WHEEL) drawn in the cockpit's view: %d cars; not drawn there: %d cars "
                 "(the first: %s); no WHEEL instance: %d cars",
                 g_msv.wheel_on, g_msv.wheel_off, g_msv.wheel_off ? g_msv.wheel_off_car : "-", g_msv.wheel_none);
        matsurvey_say(log, line);
    }
    if (g_msv_rain) {
        snprintf(line, sizeof(line),
                 "matsurvey rain: %d race models with their exposure (%d open cockpits, %d closed); materials without the rain (no "
                 "program, or one that reads none): %d cars, %d materials; the rain drawn over a mod's shader: %d cars, %d materials; "
                 "over the port's unlit programs: %d cars, %d materials; outside parts facing up over the body's middle dry by their "
                 "exposure: %d cars, %d parts, %.2f m2; the cabin's glass without the windscreen's water: %d cars, %d parts; the "
                 "windscreen's water over a mod's shader: %d cars; closed cars without a glass's unwrap: %d",
                 g_msv.rn_made, g_msv.rn_open, g_msv.rn_closed, g_msv.rn_none_cars, g_msv.rn_none_mats, g_msv.rn_mod_cars, g_msv.rn_mod_mats,
                 g_msv.rn_unlit_cars, g_msv.rn_unlit_mats, g_msv.rn_up_cars, g_msv.rn_up_parts, g_msv.rn_up_area, g_msv.rn_glass_cars,
                 g_msv.rn_glass_parts, g_msv.rn_glassmod_cars, g_msv.rn_noglass_cars);
        matsurvey_say(log, line);
    }
}

int apps_material_survey(void (*log)(const char *line), const char *only) {
    const Rfm *rfm = current_rfm();
    if (!g_cat || g_cat->vehicle_count <= 0 || !rfm) {
        log("matsurvey: no catalog or no series");
        return 0;
    }
    if (!g_msv.on) matsurvey_start(rfm, only);
    while (g_msv.at < g_cat->vehicle_count) {
        const CatalogItem *v = &g_cat->vehicles[g_msv.at++];
        if (!content_vehicle_accepted(v)) continue;
        if (only && only[0] && !has_any(v->path, only)) continue;
        g_msv.n++;
        if (g_msv.n < g_msv_from) continue;
        matsurvey_car(v);
        return 1;
    }
    matsurvey_report_showroom(log, rfm);
    matsurvey_report_race(log);
    if (g_survey_fd >= 0) plat_close(g_survey_fd);
    g_survey_fd = -1;
    g_msv.on = 0;
    return 0;
}

/* ---- port tool "partsurvey" (autotest.txt; "partsurvey=PART": only the VEH whose path holds PART) ----
   Each car of the series loaded as the showroom loads it (the showroom picked, ~Showroom, or the series' own), one
   model a call (a frame of the menus), once for each distinct GEN (the VEH's folder and its Graphics= value: the
   liveries of a car share it); what became of its meshes (spin_parts_end) in <port dir>/partsurvey.txt, then for each
   cause the cars and meshes or parts it touches. */
static struct {
    int on, at, n, loaded, clean;
    int cars[PART_ITEMS], items[PART_ITEMS];
    char (*seen)[PATH_CAP + 96];
    int seen_n, seen_cap;
    uint64_t t0;
} g_psv;

int apps_part_survey(void (*log)(const char *line), const char *only) {
    char line[700], path[PATH_CAP];
    const Rfm *rfm = current_rfm();
    const char *room;
    int b;
    if (!g_cat || g_cat->vehicle_count <= 0 || !rfm) {
        log("partsurvey: no catalog or no series");
        return 0;
    }
    if (!g_psv.on) {
        free(g_psv.seen);
        memset(&g_psv, 0, sizeof(g_psv));
        g_psv.on = 1;
        g_psv.t0 = thread_now_us();
        snprintf(path, sizeof(path), "%s/partsurvey.txt", plat_port_dir());
        g_survey_fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
        spin_set_vehicles_dir(rfm->vehicles_dir);
        content_filter(g_cat, rfm, owned_test, 0);
        room = settings_string("~Showroom", plat_showroom());
        snprintf(line, sizeof(line), "partsurvey: series %s, each distinct GEN of its accepted cars loaded as the showroom loads it, the showroom %s%s%s",
                 rfm->name, room && room[0] ? room : "of the series", only && only[0] ? "; those whose path holds " : "", only && only[0] ? only : "");
        survey_write(line);
    }
    while (g_psv.at < g_cat->vehicle_count) {
        const CatalogItem *v = &g_cat->vehicles[g_psv.at++];
        const char *shown = strstr(v->path, "Vehicles/");
        const char *gfx = content_field(v, "Graphics");
        const char *slash = strrchr(v->path, '/');
        char key[PATH_CAP + 96];
        SpinPartSurvey ps;
        int ok, k, hit = 0;
        if (!content_vehicle_accepted(v)) continue;
        if (only && only[0] && !has_any(v->path, only)) continue;
        snprintf(key, sizeof(key), "%.*s|%s", slash ? (int)(slash - v->path) : 0, v->path, gfx ? gfx : "");
        for (k = 0; k < g_psv.seen_n && strcasecmp(g_psv.seen[k], key) != 0; k++) {
        }
        if (k < g_psv.seen_n) continue;
        if (g_psv.seen_n >= g_psv.seen_cap) {
            g_psv.seen_cap = g_psv.seen_cap ? g_psv.seen_cap * 2 : 256;
            g_psv.seen = xrealloc(g_psv.seen, (size_t)g_psv.seen_cap * sizeof(g_psv.seen[0]));
        }
        str_copy(g_psv.seen[g_psv.seen_n++], sizeof(g_psv.seen[0]), key);
        g_psv.n++;
        spin_parts_begin(g_part_list);
        ok = spin_sync(v->path, 0, 0);
        snprintf(line, sizeof(line), "partsurvey %d %s (%s): %s", g_psv.n, shown ? shown + 9 : v->path, gfx ? gfx : "-", ok ? "loaded" : "NOT LOADED");
        survey_write(line);
        spin_parts_end(survey_write, shown ? shown + 9 : v->path, &ps);
        g_psv.loaded += ok != 0;
        {
            int item[PART_ITEMS];
            part_items(&ps, item);
            for (b = 0; b < PART_ITEMS; b++) {
                g_psv.cars[b] += item[b] > 0;
                g_psv.items[b] += item[b];
                /* (the instances switched off, the cockpit's parts and the game's LOD are the game's, not losses; the
                   textures kept are the car's own files, read; the lines without a mesh key and the meshes a Render=
                   hides are the game's rules) */
                if (item[b] && b != 5 && b != 7 && b != 10 && b < 11) hit = 1;
            }
        }
        g_psv.clean += ok && !hit;
        return 1;
    }
    snprintf(line, sizeof(line), "partsurvey done: %d GEN (%d loaded) of series %s, %u s; cars without a loss (the causes below but the "
             "instances off, the cockpit's parts and the game's LOD): %d",
             g_psv.n, g_psv.loaded, rfm->name, (unsigned)((thread_now_us() - g_psv.t0) / 1000000u), g_psv.clean);
    survey_write(line);
    log(line);
    for (b = 0; b < PART_ITEMS; b++) {
        snprintf(line, sizeof(line), "partsurvey cause: %s: %d cars, %d", k_part_cause[b], g_psv.cars[b],
                 g_psv.items[b]);
        survey_write(line);
        log(line);
    }
    if (g_survey_fd >= 0) plat_close(g_survey_fd);
    g_survey_fd = -1;
    free(g_psv.seen);
    g_psv.seen = 0;
    g_psv.on = 0;
    return 0;
}
