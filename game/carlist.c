/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Car Tool's list of the cars (carlist.h): the launcher's rule (orf_cars.c, the cars as its lists show them) read from
   the game's catalogue (content.h: every VEH of the copy, its mods' archives and folders included as modfs.c shows
   them with every mod read) and its series (rfm.h), with the series each car is loaded under (its own mod's first). */
#include "carlist.h"

#include "apps.h"
#include "content.h"
#include "fsutil.h"
#include "modfs.h"
#include "rfm.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* the rest of path under dir (either separator, no case), 0 when it is not under it */
static const char *under(const char *path, const char *dir) {
    size_t n = strlen(dir), i;
    if (!n) return 0;
    while (n > 0 && (dir[n - 1] == '\\' || dir[n - 1] == '/')) n--;
    for (i = 0; i < n; i++) {
        int a = (unsigned char)path[i], b = (unsigned char)dir[i];
        if (a == '/') a = '\\';
        if (b == '/') b = '\\';
        if (tolower(a) != tolower(b)) return 0;
    }
    if (path[n] == 0) return path + n;
    if (path[n] != '\\' && path[n] != '/') return 0;
    while (path[n] == '\\' || path[n] == '/') n++;
    return path + n;
}

/* a folder of the game named relative to its root ("GameData\Vehicles\"), full */
static void game_dir(const char *root, const char *rel, char *out, size_t cap) {
    char r[PATH_CAP];
    size_t n;
    str_copy(r, sizeof(r), rel);
    n = strlen(r);
    while (n > 0 && (r[n - 1] == '\\' || r[n - 1] == '/')) r[--n] = 0;
    if (!resolve_from(root, r, out, cap)) snprintf(out, cap, "%s/%s", root, r);
}

typedef struct Series {
    const Rfm *rfm;
    char vdir[PATH_CAP];
    char arc[128]; /* the archive its rFm is read from ("" the game's folder: one of the game's series, which read every
                      mod) */
    int all;       /* its filter takes every vehicle ("*") */
} Series;

static int cmp_car_by_folder(const void *a, const void *b) {
    const CarToolCar *x = a, *y = b;
    int r = strcasecmp(x->folder, y->folder);
    if (!r) r = strcasecmp(x->second, y->second);
    if (!r) r = strcasecmp(x->name, y->name);
    return r;
}

static int filter_all(const char *f) {
    while (*f == ' ' || *f == '\t') f++;
    if (*f != '*') return 0;
    for (f++; *f == ' ' || *f == '\t'; f++) {
    }
    return !*f;
}

/* The series the cars are read by: those of the list (Mod Name, a filter that does not take every vehicle: named in
   l), then those that take every one; *count of them, malloc'd, 0 out of memory. base: the copy's own VehiclesDir. */
static Series *mod_series_read(CarList *l, const RfmList *rl, const char *root, char *base, size_t cap, int *count) {
    char rel[PATH_CAP];
    Series *ser = calloc((size_t)rl->count + 1, sizeof(*ser));
    int nser = 0, i;
    *count = 0;
    if (!ser) return 0;
    rfm_config_ini_value(root, "VehiclesDir", "GameData\\Vehicles\\", rel, sizeof(rel));
    game_dir(root, rel, base, cap);
    for (i = 0; i < rl->count; i++) {
        const Rfm *r = &rl->items[i];
        Series *s = &ser[nser];
        if (!r->vehicle_filter[0]) continue;
        s->rfm = r;
        s->all = filter_all(r->vehicle_filter);
        modfs_archive_of(r->path, s->arc, sizeof(s->arc));
        if (r->vehicles_dir[0]) game_dir(root, r->vehicles_dir, s->vdir, sizeof(s->vdir));
        else str_copy(s->vdir, sizeof(s->vdir), base);
        if (!s->all) {
            if (l->nmods >= CARLIST_MODS) continue;
            str_copy(l->mod[l->nmods], sizeof(l->mod[0]), r->name[0] ? r->name : r->file);
            l->nmods++;
        }
        nser++;
    }
    *count = nser;
    return ser;
}

/* A vehicle's VehiclesDir: the longest of the copy's and its series' that holds it; 0 when none does. */
static const char *vehicle_vdir(const char *veh, const char *base, const Series *ser, int nser) {
    const char *vdir = base;
    int k;
    for (k = 0; k < nser; k++) {
        if (under(veh, ser[k].vdir) && strlen(ser[k].vdir) > strlen(vdir)) vdir = ser[k].vdir;
    }
    return under(veh, vdir) ? vdir : 0;
}

/* A series' rank among those that take a vehicle (CarListTry's order): 0 its own archive's (the one the vehicle comes
   from, varc; "" the game's folder), 1 one of the game's series (they read every mod), 2 another archive's (it reads
   the vehicle only when its archive is no series' mod); 3 and 4 a series taking every vehicle, its own archive's
   first. */
static int series_rank(const Series *s, const char *varc) {
    int own = s->arc[0] && varc[0] && strcasecmp(s->arc, varc) == 0;
    if (s->all) return own ? 3 : 4;
    return own ? 0 : !s->arc[0] ? 1 : 2;
}

/* A series (its rFm file name rfm, its key: its rank, then its place in the list) takes one of the car's vehicles, veh:
   kept among the car's tries in the order of their keys (keys[]: theirs), each series once with the first vehicle of
   its best key, CARLIST_TRIES at most. 1 when it became the first try: the car's series and vehicle. */
static int try_add(CarToolCar *c, int *keys, int key, const char *rfm, const char *veh) {
    int i, at;
    for (i = 0; i < c->ntries && strcasecmp(c->tries[i].rfm, rfm) != 0; i++) {
    }
    if (i < c->ntries) {
        if (keys[i] <= key) return 0;
        memmove(&c->tries[i], &c->tries[i + 1], (size_t)(c->ntries - i - 1) * sizeof(c->tries[0]));
        memmove(&keys[i], &keys[i + 1], (size_t)(c->ntries - i - 1) * sizeof(keys[0]));
        c->ntries--;
    }
    for (at = 0; at < c->ntries && keys[at] <= key; at++) {
    }
    if (at >= CARLIST_TRIES) return 0;
    if (c->ntries == CARLIST_TRIES) c->ntries--;
    memmove(&c->tries[at + 1], &c->tries[at], (size_t)(c->ntries - at) * sizeof(c->tries[0]));
    memmove(&keys[at + 1], &keys[at], (size_t)(c->ntries - at) * sizeof(keys[0]));
    str_copy(c->tries[at].rfm, sizeof(c->tries[at].rfm), rfm);
    str_copy(c->tries[at].veh, sizeof(c->tries[at].veh), path_base(veh));
    keys[at] = key;
    c->ntries++;
    return at == 0;
}

/* A car that a series of its own takes keeps no try of a series taking every vehicle (keys at or above every_key,
   last in the order): such a series reads every mod, its car would not be read with its own series' files only. A car
   that only such series take (the list's "in no series") keeps them. */
static void tries_without_every_vehicle(CarToolCar *c, const int *keys, int every_key) {
    if (c->ntries == 0 || keys[0] >= every_key) return;
    while (keys[c->ntries - 1] >= every_key) c->ntries--;
}

int carlist_gen_vehicles(const char *gen, int (*each)(const char *veh, const char *vdir, void *ctx), void *ctx) {
    const Catalog *cat = apps_catalog();
    const RfmList *rl = apps_rfm_list();
    const char *root = apps_root();
    char base[PATH_CAP], stem[128];
    CarList named;
    Series *ser;
    int nser, i, ok = 1;
    memset(&named, 0, sizeof(named));
    if (!cat || !rl || !root || !(ser = mod_series_read(&named, rl, root, base, sizeof(base), &nser))) return 0;
    path_stem(gen, stem, sizeof(stem));
    for (i = 0; ok && i < cat->vehicle_count; i++) {
        const CatalogItem *v = &cat->vehicles[i];
        const char *graphics = content_field(v, "Graphics"), *vdir;
        char name[128], dir[PATH_CAP], found[PATH_CAP];
        path_stem(graphics ? graphics : "", name, sizeof(name));
        if (strcasecmp(name, stem) != 0 || !(vdir = vehicle_vdir(v->path, base, ser, nser))) continue;
        parent_of(v->path, dir, sizeof(dir));
        if (!veh_ref_find(dir, vdir, graphics, ".gen", found, sizeof(found)) || strcasecmp(found, gen) != 0) continue;
        ok = each(v->path, vdir, ctx);
    }
    free(ser);
    return ok;
}

int carlist_build(CarList *l) {
    const Catalog *cat = apps_catalog();
    const RfmList *rl = apps_rfm_list();
    const char *root = apps_root();
    Series *ser;
    int nser, i, cap = 0, last = -1;
    char base[PATH_CAP];
    /* each car's tries' keys (try_add) */
    int (*keys)[CARLIST_TRIES] = 0;
    memset(l, 0, sizeof(*l));
    if (!cat || !rl || !root || !(ser = mod_series_read(l, rl, root, base, sizeof(base), &nser))) return 0;
    fs_cache_begin();
    for (i = 0; i < cat->vehicle_count; i++) {
        const CatalogItem *v = &cat->vehicles[i];
        const char *hname = content_field(v, "HDVehicle"), *vdir, *in;
        char dir[PATH_CAP], hdv[PATH_CAP], hrel[PATH_CAP], varc[128];
        CarToolCar *c = 0;
        int k, mi;
        if (!hname || !hname[0]) continue;
        vdir = vehicle_vdir(v->path, base, ser, nser);
        if (!vdir) continue;
        parent_of(v->path, dir, sizeof(dir));
        if (!veh_ref_find(dir, vdir, hname, ".hdv", hdv, sizeof(hdv))) continue;
        in = under(hdv, root);
        str_copy(hrel, sizeof(hrel), in ? in : hdv);
        for (k = 0; hrel[k]; k++) {
            if (hrel[k] == '/') hrel[k] = '\\';
        }
        /* its car: the vehicles of a folder come together, the last one first */
        if (last >= 0 && strcasecmp(l->car[last].hdv, hrel) == 0) c = &l->car[last];
        for (k = 0; !c && k < l->n; k++) {
            if (strcasecmp(l->car[k].hdv, hrel) == 0) c = &l->car[k];
        }
        if (!c) {
            const char *f = under(hdv, base), *ex;
            if (l->n == cap) {
                int nc = cap ? cap * 2 : 256;
                CarToolCar *p = realloc(l->car, (size_t)nc * sizeof(*p));
                int(*q)[CARLIST_TRIES];
                if (p) l->car = p;
                q = p ? realloc(keys, (size_t)nc * sizeof(*q)) : 0;
                if (q) keys = q;
                if (!p || !q) break;
                cap = nc;
            }
            c = &l->car[l->n];
            memset(c, 0, sizeof(*c));
            str_copy(c->hdv, sizeof(c->hdv), hrel);
            path_stem(hdv, c->name, sizeof(c->name));
            /* its folders under VehiclesDir: the first (its group when no series takes it), the second */
            if (f) {
                const char *b = f, *e = strpbrk(b, "\\/");
                if (e) {
                    snprintf(c->folder, sizeof(c->folder), "%.*s", (int)(e - b), b);
                    b = e + 1;
                    e = strpbrk(b, "\\/");
                    if (e) snprintf(c->second, sizeof(c->second), "%.*s", (int)(e - b), b);
                }
            }
            if (!c->folder[0]) path_stem(base, c->folder, sizeof(c->folder));
            ex = content_field(v, "Description");
            if (!ex || !ex[0]) ex = v->team;
            str_copy(c->example, sizeof(c->example), ex ? ex : "");
            str_copy(c->veh, sizeof(c->veh), v->path);
            str_copy(c->vdir, sizeof(c->vdir), vdir);
            last = l->n++;
        } else {
            last = (int)(c - l->car);
        }
        c->vehicles++;
        /* its series (the tree's), and those it may be loaded under, its own mod's first (CarListTry): the vehicle it
           is loaded by is the first try's */
        modfs_archive_of(v->path, varc, sizeof(varc));
        for (k = 0, mi = 0; k < nser; k++) {
            const Series *s = &ser[k];
            int takes = under(v->path, s->vdir) && rfm_filter_match(s->rfm->vehicle_filter, v->classes ? v->classes : "");
            if (takes && !s->all && mi < 32) c->in_mod |= 1u << mi;
            if (takes && try_add(c, keys[last], series_rank(s, varc) * (nser + 1) + k, s->rfm->file, v->path)) {
                str_copy(c->rfm, sizeof(c->rfm), s->rfm->file);
                str_copy(c->veh, sizeof(c->veh), v->path);
                str_copy(c->vdir, sizeof(c->vdir), vdir);
            }
            if (!s->all) mi++;
        }
    }
    fs_cache_end();
    for (i = 0; i < l->n; i++) tries_without_every_vehicle(&l->car[i], keys[i], 3 * (nser + 1));
    free(keys);
    free(ser);
    if (l->n > 1) qsort(l->car, (size_t)l->n, sizeof(*l->car), cmp_car_by_folder);
    return 1;
}

void carlist_free(CarList *l) {
    free(l->car);
    memset(l, 0, sizeof(*l));
}
