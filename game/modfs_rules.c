/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Which file each path of the index reads (modfs_internal.h): the conflicts between archives and with the game's
   folder, the entries made over another archive's file, the session's views, and the series' archive read first
   (modfs_select). */
#include "modfs_internal.h"

Clash *g_clash;
int g_clash_n, g_clash_cap, g_clash_game, g_clash_arcs;

static void clash(int over, int under, int node) {
    char rel[PATH_CAP];
    if (over < 0) g_clash_game++;
    else g_clash_arcs++;
    if (g_clash_n >= 200) return;
    if (g_clash_n == g_clash_cap) {
        g_clash_cap = g_clash_cap ? g_clash_cap * 2 : 32;
        g_clash = xrealloc(g_clash, (size_t)g_clash_cap * sizeof(Clash));
    }
    node_rel(node, rel, sizeof(rel));
    g_clash[g_clash_n].over = over;
    g_clash[g_clash_n].under = under;
    str_copy(g_clash[g_clash_n].path, sizeof(g_clash[0].path), rel);
    g_clash_n++;
}

Aside *g_aside;
int g_aside_n, g_aside_cap, g_aside_all;

/* The node of a path under the game's root ('/' between its segments), -1 when the archives mounted so far have none. */
static int node_find(const char *rel) {
    char seg[PATH_CAP_SEG];
    const char *p = rel;
    int cur = 0;
    while (*p && cur >= 0) {
        size_t n = 0;
        while (*p == '/') p++;
        while (p[n] && p[n] != '/') n++;
        if (!n) break;
        if (n >= sizeof(seg) || !g_modfs.nodes[cur].is_dir) return -1;
        memcpy(seg, p, n);
        seg[n] = 0;
        p += n;
        cur = child_of(cur, seg);
    }
    return cur;
}

/* An entry made over another archive's file (ArcOver: that file's size and CRC) fits the member (arc, entry): that very
   file. */
static int over_fits(int oa, int oe, int arc, int entry) {
    const ArcOver *o = arc_over(&g_modfs.arcs[oa].list, oe);
    const ArcEntry *u = arc >= 0 && arc != oa && entry >= 0 ? &g_modfs.arcs[arc].list.e[entry] : 0;
    /* a folder's file: its CRC read now, once (the walk gives none) */
    if (o && u && !u->has_crc && u->size == o->size && g_modfs.arcs[arc].kind == ARC_DIR) dir_crc(&g_modfs.arcs[arc], entry);
    return o && u && u->size == o->size && u->has_crc && u->crc == o->crc;
}

/* An entry made over another archive's file that does not fit the file read at its path (under: that file's archive,
   -1 none), kept for the log. */
void aside_note(int ai, int entry, int under, int under_entry, const char *rel) {
    const ArcOver *o = arc_over(&g_modfs.arcs[ai].list, entry);
    const ArcEntry *u = under >= 0 && under_entry >= 0 ? &g_modfs.arcs[under].list.e[under_entry] : 0;
    Aside *s;
    g_modfs.arcs[ai].aside++;
    g_aside_all++;
    if (g_aside_n >= 200 || !o) return;
    if (g_aside_n == g_aside_cap) {
        g_aside_cap = g_aside_cap ? g_aside_cap * 2 : 16;
        g_aside = xrealloc(g_aside, (size_t)g_aside_cap * sizeof(Aside));
    }
    s = &g_aside[g_aside_n++];
    memset(s, 0, sizeof(*s));
    s->arc = ai;
    s->under = u ? under : -1;
    s->size = o->size;
    s->crc = o->crc;
    if (u) {
        s->under_size = u->size;
        s->under_crc = u->crc;
        s->under_crc_known = u->has_crc;
    }
    str_copy(s->path, sizeof(s->path), rel);
}

/* One archive's entries made over another archive's file (modarc.h ArcOver), after every archive's other entries: each
   is kept at the node of its path, read only over that very file (resolve). Without a file of another archive at its
   path it is set aside. */
void mount_overs(int ai) {
    Arc *a = &g_modfs.arcs[ai];
    int i;
    for (i = 0; a->list.nover && i < a->list.n; i++) {
        const ArcEntry *e = &a->list.e[i];
        char rel[PATH_CAP];
        int c;
        if (e->is_dir || !arc_over(&a->list, i) || !arc_map(a->mounts, a->mount_n, e->name, rel, sizeof(rel))) continue;
        name_from_system(rel, sizeof(rel));
        c = node_find(rel);
        if (c <= 0 || g_modfs.nodes[c].is_dir || g_modfs.nodes[c].base_arc < 0 || g_modfs.nodes[c].base_arc == ai) {
            aside_note(ai, i, -1, -1, rel);
            continue;
        }
        /* Of two archives made over the same path, the last in alphabetical order. */
        clash(ai, g_modfs.nodes[c].base_arc, c);
        g_modfs.nodes[c].over_arc = ai;
        g_modfs.nodes[c].over_entry = i;
        a->node[i] = c;
        a->files++;
        if (a->kind == ARC_ZIP && e->method == ARC_STORED) a->stored++;
        else a->packed++;
        if (!e->readable) a->unread++;
    }
}

uint64_t modfs_keep_key(const char *rel, uint64_t size, uint32_t crc) {
    uint64_t h = 1469598103934665603ull;
    int k;
    while (*rel) {
        h ^= name_fs_upper((unsigned char)*rel++);
        h *= 1099511628211ull;
    }
    for (k = 0; k < 8; k++) {
        h ^= (uint8_t)(size >> (8 * k));
        h *= 1099511628211ull;
    }
    for (k = 0; k < 4; k++) {
        h ^= (uint8_t)(crc >> (8 * k));
        h *= 1099511628211ull;
    }
    return h;
}

/* Protocol 22: the session's view an archive of Mods is read under (modfs_session's views: the player's archive of the
   server's name), -1 none. */
static int arc_view(const Arc *a) {
    char p[PATH_CAP];
    int v;
    if (a->kind == ARC_DIR || a->rel[0] || a->pack) return -1;
    for (v = 0; v < g_modfs.view_n; v++) {
        snprintf(p, sizeof(p), "%s/%s", g_modfs.mods, g_modfs.views[v].rel);
        if (name_fs_cmp(a->path, p) == 0) return v;
    }
    return -1;
}

/* Whether a view hides an entry of its archive: under GameData or rFm (the session's reading of the tracks, cars and
   series), not one of the server's members it has the same. */
static int view_hides(int v, const ArcEntry *e, const char *rel) {
    uint64_t key;
    if (v < 0 || !(strncasecmp(rel, "GameData/", 9) == 0 || strncasecmp(rel, "rFm/", 4) == 0)) return 0;
    if (e->is_dir) return 1;
    key = modfs_keep_key(rel, e->size, e->crc);
    return !e->has_crc || !bsearch(&key, g_modfs.views[v].keep, (size_t)g_modfs.views[v].nkeep, sizeof(uint64_t), cmp_u64);
}

/* One archive's entries put in the tree (in the archives' alphabetical order: a later one replaces an earlier one's
   file of the same path; the entries made over another archive's file wait for mount_overs). In a session, the members
   its view hides (protocol 22) are not put there. */
void mount_entries(int ai) {
    Arc *a = &g_modfs.arcs[ai];
    int i;
    a->view = arc_view(a);
    a->hidden = 0;
    for (i = 0; i < a->list.n; i++) {
        const ArcEntry *e = &a->list.e[i];
        const ArcOver *o = a->list.nover ? arc_over(&a->list, i) : 0;
        char rel[PATH_CAP], seg[PATH_CAP_SEG];
        const char *p;
        int cur = 0;
        if (o && !e->is_dir) continue;
        if (!arc_map(a->mounts, a->mount_n, e->name, rel, sizeof(rel))) continue;
        if (view_hides(a->view, e, rel)) {
            a->hidden += !e->is_dir;
            continue;
        }
        /* The game's bytes (page 1252), as the machine's listings give names (name_from_system; a folder's names are
           a listing's already). */
        if (a->kind != ARC_DIR) name_from_system(rel, sizeof(rel));
        a->node[i] = 0;
        p = rel;
        while (*p) {
            size_t n = 0;
            int last, c;
            while (*p == '/') p++;
            while (p[n] && p[n] != '/') n++;
            if (!n || n >= sizeof(seg)) break;
            memcpy(seg, p, n);
            seg[n] = 0;
            p += n;
            while (*p == '/') p++;
            last = !*p;
            c = child_of(cur, seg);
            if (!last || e->is_dir) {
                if (c < 0) c = node_add(cur, seg, 1, ai);
                else if (!g_modfs.nodes[c].is_dir) {
                    /* A file of an earlier archive where this one has a folder: the folder is read. */
                    clash(ai, g_modfs.nodes[c].arc, c);
                    g_modfs.arcs[g_modfs.nodes[c].arc].replaced++;
                    g_modfs.nodes[c].is_dir = 1;
                    g_modfs.nodes[c].child = -1;
                    g_modfs.nodes[c].arc = g_modfs.nodes[c].base_arc = ai;
                    g_modfs.nodes[c].entry = g_modfs.nodes[c].base_entry = -1;
                }
                cur = c;
                if (last) a->node[i] = c;
                continue;
            }
            if (c < 0) {
                c = node_add(cur, seg, 0, ai);
            } else {
                if (g_modfs.nodes[c].arc != ai || g_modfs.nodes[c].is_dir) {
                    clash(ai, g_modfs.nodes[c].arc, c);
                    if (g_modfs.nodes[c].arc >= 0 && g_modfs.nodes[c].arc != ai && !g_modfs.nodes[c].is_dir) g_modfs.arcs[g_modfs.nodes[c].arc].replaced++;
                }
                g_modfs.nodes[c].is_dir = 0;
                g_modfs.nodes[c].child = -1;
                g_modfs.nodes[c].arc = ai;
            }
            g_modfs.nodes[c].entry = i;
            g_modfs.nodes[c].base_arc = ai;
            g_modfs.nodes[c].base_entry = i;
            a->node[i] = c;
            a->files++;
            if (a->kind == ARC_ZIP && e->method == ARC_STORED) a->stored++;
            else a->packed++;
            if (!e->readable) a->unread++;
            if (ends_with_ci(seg, ".veh")) a->veh++;
            else if (ends_with_ci(seg, ".gdb")) a->gdb++;
            else if (ends_with_ci(seg, ".rfm")) a->rfm++;
        }
    }
}

/* Each folder's children in NTFS's order. */
void sort_children(void) {
    int *list = 0, cap = 0, n, i, c;
    for (i = 0; i < g_modfs.node_n; i++) {
        if (!g_modfs.nodes[i].is_dir) continue;
        n = 0;
        for (c = g_modfs.nodes[i].child; c >= 0; c = g_modfs.nodes[c].next) {
            if (n == cap) {
                cap = cap ? cap * 2 : 256;
                list = xrealloc(list, (size_t)cap * sizeof(int));
            }
            list[n++] = c;
        }
        if (n < 2) continue;
        {
            /* An insertion sort by nt_order, stable (a folder holds a few hundred names at most in practice). */
            int x, y;
            for (x = 1; x < n; x++) {
                int v = list[x];
                for (y = x - 1; y >= 0 && nt_order(node_name(list[y]), node_name(v)) > 0; y--) list[y + 1] = list[y];
                list[y + 1] = v;
            }
        }
        g_modfs.nodes[i].child = list[0];
        for (c = 0; c + 1 < n; c++) g_modfs.nodes[list[c]].next = list[c + 1];
        g_modfs.nodes[list[n - 1]].next = -1;
    }
    free(list);
}

/* The archives' names the game's folder has itself (its file or folder is read first): marked and listed, folder by
   folder, from the machine's listings of the folders both have. */
void game_clashes(int n, const char *path) {
    PlatDirEntry ent;
    char rel[PATH_CAP];
    int d = plat_sys_dir_open(path), c, filt = only_listed(path, rel, sizeof(rel));
    if (d < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        c = child_of(n, ent.name);
        if (c < 0) continue;
        /* (Mods folder only: a mod's file installed loose is not the game's: the archive's is read) */
        if (filt && entry_left_out(rel, ent.name)) continue;
        g_modfs.nodes[c].game = 1;
        if (!g_modfs.nodes[c].is_dir || !ent.st.is_dir) {
            clash(-1, g_modfs.nodes[c].arc, c);
            if (g_modfs.nodes[c].arc >= 0) g_modfs.arcs[g_modfs.nodes[c].arc].shadowed++;
        }
    }
    plat_sys_dir_close(d);
    for (c = g_modfs.nodes[n].child; c >= 0; c = g_modfs.nodes[c].next) {
        if (g_modfs.nodes[c].is_dir && g_modfs.nodes[c].game && g_modfs.nodes[c].child >= 0) {
            char sub[PATH_CAP];
            snprintf(sub, sizeof(sub), "%s/%s", path, node_name(c));
            game_clashes(c, sub);
        }
    }
}

/* The session's path k's archive mounted now (its place in g_modfs.arcs), -1 none. */
static int sess_arc_at(int k) {
    char p[PATH_CAP];
    int i;
    snprintf(p, sizeof(p), "%s/%s", g_modfs.mods, g_modfs.sess[k]);
    for (i = 0; i < g_modfs.arc_n; i++)
        if (!g_modfs.arcs[i].pack && g_modfs.arcs[i].kind != ARC_DIR && name_fs_cmp(g_modfs.arcs[i].path, p) == 0)
            return i;
    return -1;
}

/* The session's archives (modfs_session) mounted now, in the session's order: their places in g_modfs.arcs; head (may be 0):
   each one's group (protocol 22: a view's part is its archive's, any other its own). */
static int sess_arcs_g(int *idx, int *head, int cap) {
    int n = 0, k, v;
    for (k = 0; k < g_modfs.sess_n && n < cap; k++) {
        int i = sess_arc_at(k);
        if (i < 0) continue;
        idx[n] = i;
        if (head) {
            head[n] = i;
            for (v = 0; v < g_modfs.view_n; v++) {
                const int f = g_modfs.views[v].parts_first;
                if (k >= f && k < f + g_modfs.views[v].parts_n) {
                    int w;
                    for (w = 0; w < g_modfs.sess_n && strcmp(g_modfs.sess[w], g_modfs.views[v].rel) != 0; w++) {
                    }
                    if (w < g_modfs.sess_n && (w = sess_arc_at(w)) >= 0) head[n] = w;
                }
            }
        }
        n++;
    }
    return n;
}

int sess_arcs(int *idx, int cap) {
    return sess_arcs_g(idx, 0, cap);
}

/* What a node's reading is: the game's loose file (-1, -1), else its archive's member. */
static void node_read(const Node *n, int *arc, int *entry) {
    if (n->game && !n->first) {
        *arc = *entry = -1;
    } else {
        *arc = n->arc;
        *entry = n->entry;
    }
}

/* A path's kind for the readers that keep what they read (ModfsChange). */
static void change_kind(int n, ModfsChange *out) {
    char rel[PATH_CAP];
    const char *dot;
    if (!out) return;
    node_rel(n, rel, sizeof(rel));
    dot = strrchr(rel, '.');
    if (strncasecmp(rel, "GameData/Vehicles/", 18) == 0 || strncasecmp(rel, "GameData/Locations/", 19) == 0 || strncasecmp(rel, "rFm/", 4) == 0 ||
        (dot && (strcasecmp(dot, ".veh") == 0 || strcasecmp(dot, ".gdb") == 0 || strcasecmp(dot, ".rfm") == 0)))
        out->catalog++;
    if (dot && (strcasecmp(dot, ".wav") == 0 || strcasecmp(dot, ".mp3") == 0 || strcasecmp(dot, ".sfx") == 0)) out->sounds++;
    if (strncasecmp(rel, "UIData/", 7) == 0) out->ui++;
    if (dot && strcasecmp(dot, ".mas") == 0) out->mas++;
}

/* Each file's member for the series' archive sel (-1 none; PORTING "Mod archives (port choice)"): the series' archive's
   own first, read before the game's file of the same path; else the last archive in alphabetical order (the game's
   file, when there is one, read first). Then an entry made over another archive's file (the launcher's rain tyres)
   above that member when it is that very file. Above both, in a multiplayer session (modfs_session), the session's
   archives: the server's own, read wherever they have a file (UIData aside: the menus stay the player's) before the
   series' archive and every other archive, by the server's own rule among them (the last in the session's order: its
   series' archive, else the last by name) and with the game's folder (the session's series' archive before the game's
   file of the same path, any other after it, as the server reads them). Returns the files whose reading changed (out:
   of which kinds). */
int resolve(int sel, ModfsChange *out) {
    int32_t *se = 0, *ss = 0, *sa = 0, *ahead = 0;
    int i, changed = 0, sidx[MODFS_SESSION_MAX], shead[MODFS_SESSION_MAX], sn = sess_arcs_g(sidx, shead, MODFS_SESSION_MAX), k;
    if (sn) {
        /* (each session's archive's group: a view's parts read as its archive, protocol 22) */
        ahead = xmalloc((size_t)(g_modfs.arc_n ? g_modfs.arc_n : 1) * sizeof(int32_t));
        for (i = 0; i < g_modfs.arc_n; i++) ahead[i] = i;
        for (k = 0; k < sn; k++) ahead[sidx[k]] = shead[k];
    }
    if (sn) {
        int ui = child_of(0, "UIData");
        ss = xmalloc((size_t)g_modfs.node_n * sizeof(int32_t));
        sa = xmalloc((size_t)g_modfs.node_n * sizeof(int32_t));
        for (i = 0; i < g_modfs.node_n; i++) ss[i] = sa[i] = -1;
        /* (in the session's order: the last one read where two have a file) */
        for (k = 0; k < sn; k++) {
            const Arc *a = &g_modfs.arcs[sidx[k]];
            for (i = 0; i < a->list.n; i++) {
                int c = a->node[i], up = c;
                if (c <= 0 || a->list.e[i].is_dir || g_modfs.nodes[c].is_dir || (a->list.nover && arc_over(&a->list, i))) continue;
                while (up > 0 && g_modfs.nodes[up].parent > 0) up = g_modfs.nodes[up].parent;
                if (ui > 0 && up == ui) continue;
                ss[c] = i;
                sa[c] = sidx[k];
            }
        }
    }
    if (sel >= 0) {
        const Arc *a = &g_modfs.arcs[sel];
        se = xmalloc((size_t)g_modfs.node_n * sizeof(int32_t));
        for (i = 0; i < g_modfs.node_n; i++) se[i] = -1;
        for (i = 0; i < a->list.n; i++) {
            int c = a->node[i];
            if (c > 0 && !a->list.e[i].is_dir && !g_modfs.nodes[c].is_dir && !(a->list.nover && arc_over(&a->list, i))) se[c] = i;
        }
        if (!g_modfs.menus) {
            /* ~Mod Menus 0 (the player's choice): the menus stay the game's whatever the series, every file under
               UIData read as without a series' archive. */
            int ui = child_of(0, "UIData");
            for (i = 1; ui > 0 && i < g_modfs.node_n; i++) {
                int up = i;
                if (se[i] < 0) continue;
                while (g_modfs.nodes[up].parent > 0) up = g_modfs.nodes[up].parent;
                if (up == ui) se[i] = -1;
            }
        }
    }
    g_modfs.first_n = 0;
    for (i = 1; i < g_modfs.node_n; i++) {
        Node *n = &g_modfs.nodes[i];
        int arc, entry, first, ra, re, na, ne;
        if (n->is_dir) continue;
        if (sa && sa[i] >= 0) {
            arc = sa[i];
            entry = ss[i];
            first = ahead[sa[i]] == sel ? n->game : 0;
        } else if (se && se[i] >= 0) {
            arc = sel;
            entry = se[i];
            first = n->game;
        } else {
            arc = n->base_arc;
            entry = n->base_entry;
            first = 0;
        }
        if (n->over_arc >= 0 && over_fits(n->over_arc, n->over_entry, arc, entry)) {
            arc = n->over_arc;
            entry = n->over_entry;
        }
        node_read(n, &ra, &re);
        n->arc = arc;
        n->entry = entry;
        n->first = (uint8_t)first;
        g_modfs.first_n += first;
        node_read(n, &na, &ne);
        if (ra != na || re != ne) {
            changed++;
            change_kind(i, out);
        }
    }
    free(se);
    free(ss);
    free(sa);
    free(ahead);
    if (out) out->files += changed;
    return changed;
}

/* The archive that holds a series' rFm file (its path under the game's root): the one whose member is read there
   without a series chosen; -1 when the game's folder has that file itself or no archive has it. */
int series_arc(const char *rfm_path) {
    int n = rfm_path && rfm_path[0] ? node_of(rfm_path) : -1, sidx[MODFS_SESSION_MAX], shead[MODFS_SESSION_MAX], sn, k, i;
    if (n <= 0 || g_modfs.nodes[n].is_dir) return -1;
    /* in a multiplayer session, the session's archive that has it (the server's series' archive; protocol 22: a view's
       part is its archive's) */
    sn = sess_arcs_g(sidx, shead, MODFS_SESSION_MAX);
    for (k = sn - 1; k >= 0; k--) {
        const Arc *a = &g_modfs.arcs[sidx[k]];
        for (i = 0; i < a->list.n; i++)
            if (a->node[i] == n && !a->list.e[i].is_dir) return shead[k];
    }
    if (g_modfs.nodes[n].game || g_modfs.nodes[n].base_arc < 0) return -1;
    return g_modfs.nodes[n].base_arc;
}


int modfs_select(const char *rfm_path, ModfsLog log, ModfsChange *out) {
    int r;
    idx_lock();
    r = select_idx(rfm_path, log, out);
    idx_unlock();
    return r;
}

int select_idx(const char *rfm_path, ModfsLog log, ModfsChange *out) {
    char line[700];
    ModfsChange c;
    uint64_t t0 = thread_now_us();
    int sel, was;
    memset(&c, 0, sizeof(c));
    if (out) *out = c;
    if (!g_modfs.live) return -1;
    str_copy(g_modfs.sel_rfm, sizeof(g_modfs.sel_rfm), rfm_path ? rfm_path : "");
    sel = series_arc(rfm_path);
    if (sel == g_modfs.sel) return sel;
    was = g_modfs.sel;
    g_modfs.sel = sel;
    resolve(sel, &c);
    if (c.files) g_modfs.gen++;
    c.us = (unsigned)(thread_now_us() - t0);
    if (out) *out = c;
    if (log) {
        if (sel >= 0)
            snprintf(line, sizeof(line),
                     "mods: the series' archive (its rFm %s): %s, read before the game's folder and the other archives (%d of its files "
                     "before the game's own); %d files read from another place than before (%s): %d of the catalogue's, %d sounds, "
                     "%d MAS, %d of UIData; %.2f ms",
                     rfm_path, g_modfs.arcs[sel].name, g_modfs.first_n, c.files, was >= 0 ? g_modfs.arcs[was].name : "no series' archive", c.catalog, c.sounds,
                     c.mas, c.ui, (double)c.us / 1000.0);
        else
            snprintf(line, sizeof(line),
                     "mods: no series' archive (the series' rFm %s is not an archive's): the game's folder first, then the last archive in "
                     "alphabetical order; %d files read from another place than before (%s): %d of the catalogue's, %d sounds, %d MAS, %d "
                     "of UIData; %.2f ms",
                     rfm_path && rfm_path[0] ? rfm_path : "-", c.files, was >= 0 ? g_modfs.arcs[was].name : "none", c.catalog, c.sounds, c.mas, c.ui,
                     (double)c.us / 1000.0);
        log(line);
    }
    return sel;
}
