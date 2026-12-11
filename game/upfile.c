/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A vehicle's upgrade file (upfile.h): read as the game's reader takes it, its types, levels and their texts. */
#include "upfile.h"

#include "common.h"
#include "fsutil.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* A line as the game's reader of the upgrade file leaves it before comparing it: its leading blanks off; outside quotes
   the line's end characters are dropped, a "//" ends it, a blank between parentheses is dropped and every other
   character is upper-cased; its trailing blanks off. Returns what the reader answers: 0 a line to read, 1 an empty one,
   2 one that ends with '}', 3 a comment alone (a comment after some text: 0). */
static int up_game_line(const char *raw, char *out, size_t cap) {
    const char *p = raw;
    size_t n = 0;
    int quoted = 0, paren = 0, slash = 0, comment = 0;
    while (isspace((unsigned char)*p)) p++;
    for (; *p && n + 1 < cap; p++) {
        char c = *p;
        if (c == '"') quoted = !quoted;
        if (!quoted) {
            if (c != '/') slash = 0;
            if (c == '\n' || c == '\r') continue;
            if (c == '(') {
                paren++;
            } else if (c == ')') {
                paren--;
            } else if (c == '/') {
                if (slash) {
                    n--; /* the first '/' goes, the comment starts */
                    comment = 1;
                    break;
                }
                slash = 1;
            } else {
                if (paren && isspace((unsigned char)c)) continue;
                c = (char)toupper((unsigned char)c);
            }
        }
        out[n++] = c;
    }
    while (n > 1 && isspace((unsigned char)out[n - 1])) n--;
    out[n] = 0;
    if (comment) return n ? 0 : 3;
    if (!n || out[n - 1] == ' ') return 1;
    return out[n - 1] == '}' ? 2 : 0;
}

/* The key of a normalised line: its text before its first '=' (leading '=' passed over), compared without case. */
static const char *up_game_key(const char *norm, const char *key) {
    const char *eq;
    size_t k = strlen(key);
    while (*norm == '=') norm++;
    eq = strchr(norm, '=');
    if (!eq || (size_t)(eq - norm) != k || strncasecmp(norm, key, k) != 0) return 0;
    return eq + 1;
}

/* "Key=value" as the game's reader matches it: the value the first run after the '=' with no quote. 0 when the key is
   another or there is no value. */
static int up_game_pair(const char *norm, const char *key, char *value, size_t cap) {
    const char *v = up_game_key(norm, key);
    size_t n = 0;
    if (!v) return 0;
    while (*v == '"') v++;
    while (v[n] && v[n] != '"') n++;
    if (!n) return 0;
    if (n >= cap) n = cap - 1;
    memcpy(value, v, n);
    value[n] = 0;
    return 1;
}

/* A number of the key: its value read as a number; 0 when the key is another. */
static int up_game_num(const char *norm, const char *key, double *out) {
    const char *v = up_game_key(norm, key);
    if (!v) return 0;
    while (*v == '"' || *v == ' ' || *v == '\t') v++;
    *out = strtod(v, 0);
    return 1;
}

void upfile_name(char *dst, size_t cap, const char *src) {
    char buf[128], *s;
    str_copy(buf, sizeof(buf), src);
    s = str_trim(buf);
    if (*s == '"') {
        char *q;
        s++;
        q = strchr(s, '"');
        if (q) *q = 0;
    }
    str_copy(dst, cap, str_trim(s));
}

static void buf_add(char **text, size_t *len, size_t *cap, const char *s, size_t n) {
    if (*len + n + 2 > *cap) {
        *cap = (*len + n + 2) * 2;
        *text = xrealloc(*text, *cap);
    }
    memcpy(*text + *len, s, n);
    *len += n;
    (*text)[*len] = 0;
}

/* The lines of one level's list, gathered in the file's order before the levels are numbered by type. */
enum { L_HDV, L_CPIT, L_SFX, L_GEN, L_DESC };
typedef struct GLine {
    int level;
    unsigned char list;
    size_t off, len;
} GLine;

typedef struct GLevel {
    char name[64];
    int type, price, class_score;
    size_t minc_off, minc_len;
} GLevel;

static void gline_add(GLine **gl, int *n, int *cap, int level, int list, size_t off, size_t len) {
    if (*n == *cap) {
        *cap = *cap ? 2 * *cap : 256;
        *gl = xrealloc(*gl, (size_t)*cap * sizeof(**gl));
    }
    (*gl)[*n].level = level;
    (*gl)[*n].list = (unsigned char)list;
    (*gl)[*n].off = off;
    (*gl)[*n].len = len;
    (*n)++;
}

/* upfile_load's reading: the types as the file names them (raw_: before those without a level are dropped), the levels
   (lev) and their lists' lines (gl, their texts in tmp), the type and the level the lines go to, the class whose own
   lines and AILIST are being read. */
typedef struct UpRead {
    int raw_types;
    char raw_type[UP_TYPES][48];
    unsigned char raw_inc[UP_TYPES];
    float raw_resale[UP_TYPES];
    GLevel *lev;
    int nlev;
    GLine *gl;
    int ngl, cap_gl;
    char *tmp;
    size_t tlen, tcap;
    int cur_type, cur_level, in_class, in_list, cls;
} UpRead;

/* An AILIST's line: "Type=level", up to an empty line or one ending with '}'. */
static void ai_list_line(UpFile *u, UpRead *r, int code, char *norm) {
    char *eq;
    if (code == 1 || code == 2) {
        r->in_list = 0;
        return;
    }
    if (code == 0 && (eq = strchr(norm, '=')) != 0 && r->cls >= 0 && u->picks < UP_PICKS) {
        *eq = 0;
        upfile_name(u->pick[u->picks].type, sizeof(u->pick[0].type), norm);
        u->pick[u->picks].level = atoi(eq + 1);
        u->picks++;
        u->cls_picks[r->cls]++;
    }
}

/* A new class's own lines, up to an empty line or one ending with '}'. */
static void class_line(UpFile *u, UpRead *r, int code, const char *norm) {
    double num;
    if (code == 1 || code == 2) r->in_class = 0;
    else if (code == 0 && strcasecmp(norm, "AILIST") == 0) r->in_list = 1;
    else if (code == 0 && r->cls >= 0 && up_game_num(norm, "MaxScoreForClass", &num)) u->cls_max[r->cls] = (int)num;
}

/* The keys outside the types: UpgradeType (the type the lines after it go to), UpgradeClass (a new class: its own lines
   follow), DisplayClassOverride, BaseVehiclePrice, UnlockExperience. 0 when the line is done with. */
static int file_key(UpFile *u, UpRead *r, const char *norm) {
    char value[256];
    double num;
    int t, k;
    if (up_game_pair(norm, "UpgradeType", value, sizeof(value))) {
        for (t = 0; t < r->raw_types && strcasecmp(r->raw_type[t], value) != 0; t++) {
        }
        if (t == r->raw_types) {
            if (t >= UP_TYPES) return 0;
            str_copy(r->raw_type[t], sizeof(r->raw_type[t]), value);
            r->raw_inc[t] = 0;
            r->raw_resale[t] = 0.5f;
            r->raw_types++;
        }
        r->cur_type = t;
    } else if (up_game_pair(norm, "UpgradeClass", value, sizeof(value))) {
        for (k = 0; k < u->classes && strcasecmp(u->cls[k], value) != 0; k++) {
        }
        if (k == u->classes && k < UP_CLASSES) {
            str_copy(u->cls[k], sizeof(u->cls[k]), value);
            u->cls_first[k] = u->picks;
            u->cls_picks[k] = 0;
            u->cls_max[k] = -1;
            u->classes++;
            r->cls = k;
            r->in_class = 1;
        }
        return 0;
    } else if (up_game_pair(norm, "DisplayClassOverride", value, sizeof(value))) {
        str_copy(u->display_class, sizeof(u->display_class), value);
    } else if (up_game_num(norm, "BaseVehiclePrice", &num)) {
        u->base_price = (int)num;
    } else if (up_game_num(norm, "UnlockExperience", &num)) {
        u->unlock_exp = (int)num;
    }
    return 1;
}

/* A type's keys: UpgradeLevel (the level the lines after it go to; 0, the line done with), Incremental, ResaleValue. */
static int type_key(UpRead *r, const char *norm) {
    char value[256];
    double num;
    int k;
    if (up_game_pair(norm, "UpgradeLevel", value, sizeof(value))) {
        for (k = 0; k < r->nlev && !(r->lev[k].type == r->cur_type && strcasecmp(r->lev[k].name, value) == 0); k++) {
        }
        if (k == r->nlev) {
            if (r->nlev >= UP_LEVELS) return 0;
            memset(&r->lev[k], 0, sizeof(r->lev[k]));
            str_copy(r->lev[k].name, sizeof(r->lev[k].name), value);
            r->lev[k].type = r->cur_type;
            r->lev[k].class_score = -1;
            r->nlev++;
        }
        r->cur_level = k;
        return 0;
    }
    if (up_game_key(norm, "Instance")) {
        /* The GEN's instance the type changes (the menus' showroom): not read here. */
    } else if (up_game_num(norm, "Incremental", &num)) {
        r->raw_inc[r->cur_type] = num != 0.0 || strncasecmp(up_game_key(norm, "Incremental"), "TRUE", 4) == 0;
    } else if (up_game_num(norm, "ResaleValue", &num)) {
        r->raw_resale[r->cur_type] = (float)num;
    }
    return 1;
}

/* A level's line: Picture, Description (each line appended), MinimumClass, Price, ClassScore, IconLevel, and its lists'
   lines GEN=<TOKEN>=value, SFX=, HDV=, CPIT= (their texts gathered in tmp). */
static void level_line(UpRead *r, const char *norm) {
    char value[256];
    double num;
    int list = -1;
    size_t before = r->tlen;
    if (up_game_key(norm, "Picture")) {
    } else if (up_game_pair(norm, "Description", value, sizeof(value))) {
        buf_add(&r->tmp, &r->tlen, &r->tcap, value, strlen(value));
        list = L_DESC;
    } else if (up_game_pair(norm, "MinimumClass", value, sizeof(value))) {
        r->lev[r->cur_level].minc_off = r->tlen;
        r->lev[r->cur_level].minc_len = strlen(value);
        buf_add(&r->tmp, &r->tlen, &r->tcap, value, r->lev[r->cur_level].minc_len);
    } else if (up_game_num(norm, "Price", &num)) {
        r->lev[r->cur_level].price = (int)num;
    } else if (up_game_num(norm, "ClassScore", &num)) {
        r->lev[r->cur_level].class_score = (int)num;
    } else if (up_game_key(norm, "IconLevel")) {
    } else if (strncmp(norm, "GEN=", 4) == 0) {
        /* GEN=<TOKEN>=value: without a '<', a '>' and an '=' after it, no token. */
        char *lt = strchr(norm + 4, '<'), *gt = lt ? strchr(lt + 1, '>') : 0, *eq = gt ? strchr(gt, '=') : 0, *v, *q;
        size_t vn = 0;
        if (!eq) return;
        v = eq + 1;
        if ((q = strchr(eq, '"')) != 0) v = q + 1;
        while (v[vn] && v[vn] != '"') vn++;
        buf_add(&r->tmp, &r->tlen, &r->tcap, lt + 1, (size_t)(gt - lt - 1));
        buf_add(&r->tmp, &r->tlen, &r->tcap, "\n", 1);
        buf_add(&r->tmp, &r->tlen, &r->tcap, v, vn);
        buf_add(&r->tmp, &r->tlen, &r->tcap, "\n", 1);
        list = L_GEN;
    } else {
        size_t skip = strncmp(norm, "SFX=", 4) == 0 || strncmp(norm, "HDV=", 4) == 0 ? 4 : strncmp(norm, "CPIT=", 5) == 0 ? 5 : 0;
        if (!skip) return;
        list = norm[0] == 'S' ? L_SFX : norm[0] == 'H' ? L_HDV : L_CPIT;
        buf_add(&r->tmp, &r->tlen, &r->tcap, norm + skip, strlen(norm + skip));
        buf_add(&r->tmp, &r->tlen, &r->tcap, "\n", 1);
    }
    if (list >= 0) gline_add(&r->gl, &r->ngl, &r->cap_gl, r->cur_level, list, before, r->tlen - before);
}

/* Level k of the reading, the table's next level: its price, its names and its lists' lines. */
static void level_store(UpFile *u, const UpRead *r, int k) {
    int lv = u->levels++, i;
    u->price[lv] = r->lev[k].price;
    u->class_score[lv] = r->lev[k].class_score;
    u->name_off[lv] = u->nlen;
    buf_add(&u->ntext, &u->nlen, &u->ncap, r->lev[k].name, strlen(r->lev[k].name));
    u->nlen++;
    u->minc_off[lv] = u->nlen;
    buf_add(&u->ntext, &u->nlen, &u->ncap, r->lev[k].minc_len ? r->tmp + r->lev[k].minc_off : "", r->lev[k].minc_len);
    u->nlen++;
    u->desc_off[lv] = u->nlen;
    buf_add(&u->ntext, &u->nlen, &u->ncap, "", 0);
    u->lev_off[lv] = u->len;
    u->cp_off[lv] = u->clen;
    u->sf_off[lv] = u->slen;
    u->gn_off[lv] = u->glen;
    u->lev_len[lv] = u->cp_len[lv] = u->sf_len[lv] = u->gn_len[lv] = 0;
    for (i = 0; i < r->ngl; i++) {
        const char *src = r->tmp + r->gl[i].off;
        if (r->gl[i].level != k) continue;
        switch (r->gl[i].list) {
        case L_HDV:
            buf_add(&u->text, &u->len, &u->cap, src, r->gl[i].len);
            u->lev_len[lv] += r->gl[i].len;
            break;
        case L_CPIT:
            buf_add(&u->ctext, &u->clen, &u->ccap, src, r->gl[i].len);
            u->cp_len[lv] += r->gl[i].len;
            break;
        case L_SFX:
            buf_add(&u->stext, &u->slen, &u->scap, src, r->gl[i].len);
            u->sf_len[lv] += r->gl[i].len;
            break;
        case L_GEN:
            buf_add(&u->gtext, &u->glen, &u->gcap, src, r->gl[i].len);
            u->gn_len[lv] += r->gl[i].len;
            break;
        default:
            /* Description: each line appended. */
            buf_add(&u->ntext, &u->nlen, &u->ncap, src, r->gl[i].len);
            break;
        }
    }
    u->nlen++;
}

/* The types that have a level (the game drops the others), their levels numbered in their order, each level's lines
   together in its lists. */
static void types_number(UpFile *u, const UpRead *r) {
    int t, k;
    for (t = 0; t < r->raw_types; t++) {
        int have = 0, nt;
        for (k = 0; k < r->nlev && !have; k++) have = r->lev[k].type == t;
        if (!have) continue;
        nt = u->types++;
        str_copy(u->type[nt], sizeof(u->type[nt]), r->raw_type[t]);
        u->incremental[nt] = r->raw_inc[t];
        u->resale[nt] = r->raw_resale[t];
        u->type_first[nt] = u->levels;
        u->type_levels[nt] = 0;
        for (k = 0; k < r->nlev; k++) {
            if (r->lev[k].type != t) continue;
            u->type_levels[nt]++;
            level_store(u, r, k);
        }
    }
}

/* UpgradeType= names the type (found again by its name, case ignored, else added); UpgradeLevel= a level of the current
   type (found again by its name, else added after the others); every line after it belongs to that level up to the next
   UpgradeLevel line, past the next UpgradeType line too. In a type: Incremental, ResaleValue. In a level: Picture,
   Description (each line appended), MinimumClass, Price, ClassScore, IconLevel, then the four lists: GEN=<TOKEN>=value
   (the token between '<' and '>', the value after the '=' that follows it, from its first quote when it has one, up to
   the next quote), SFX=, HDV=, CPIT= (its five characters). UpgradeClass= names a class; when it is new, the lines
   after it up to an empty one or one ending with '}' are its own: MaxScoreForClass, and an AILIST line with its
   "Type=level" lines up to the same end (the first number of the value). DisplayClassOverride, BaseVehiclePrice,
   UnlockExperience anywhere else. */
void upfile_load(UpFile *u, const char *path) {
    uint8_t *data = 0;
    size_t size = 0;
    const char *cursor;
    UpRead r;
    u->types = u->levels = u->classes = u->picks = 0;
    u->len = u->clen = u->slen = u->glen = u->nlen = 0;
    u->base_price = u->unlock_exp = 0;
    u->display_class[0] = 0;
    u->packages = 0;
    if (!path || !path[0] || !read_file(path, &data, &size)) return;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    memset(&r, 0, sizeof(r));
    r.cur_type = r.cur_level = r.cls = -1;
    r.lev = xmalloc(sizeof(GLevel) * UP_LEVELS);
    for (cursor = (const char *)data; *cursor;) {
        char line[768], norm[768];
        int code;
        cursor = text_next_line(cursor, line, sizeof(line));
        code = up_game_line(line, norm, sizeof(norm));
        if (r.in_list) {
            ai_list_line(u, &r, code, norm);
            continue;
        }
        if (r.in_class) {
            class_line(u, &r, code, norm);
            continue;
        }
        if (code != 0) continue;
        if (!file_key(u, &r, norm)) continue;
        if (r.cur_type < 0) continue;
        if (!type_key(&r, norm)) continue;
        if (r.cur_level < 0) continue;
        level_line(&r, norm);
    }
    free(data);
    types_number(u, &r);
    /* The menus' class packages (the reader's flag at +16). */
    u->packages = u->types > 2 && u->classes > 1;
    free(r.lev);
    free(r.gl);
    free(r.tmp);
}

void upfile_free(UpFile *u) {
    free(u->text);
    free(u->ctext);
    free(u->stext);
    free(u->gtext);
    free(u->ntext);
    u->text = u->ctext = u->stext = u->gtext = u->ntext = 0;
    u->len = u->cap = u->clen = u->ccap = u->slen = u->scap = u->glen = u->gcap = u->nlen = u->ncap = 0;
    u->types = u->levels = u->classes = u->picks = 0;
}

const char *upfile_level_name(const UpFile *u, int lv) {
    return lv >= 0 && lv < u->levels && u->ntext ? u->ntext + u->name_off[lv] : "";
}

const char *upfile_level_desc(const UpFile *u, int lv) {
    return lv >= 0 && lv < u->levels && u->ntext ? u->ntext + u->desc_off[lv] : "";
}

const char *upfile_level_min_class(const UpFile *u, int lv) {
    return lv >= 0 && lv < u->levels && u->ntext ? u->ntext + u->minc_off[lv] : "";
}

const char *upfile_gen_next(const char *p, const char *end, char *token, size_t tcap, char *value, size_t vcap) {
    const char *e;
    size_t n;
    if (!p || p >= end) return 0;
    e = memchr(p, '\n', (size_t)(end - p));
    if (!e) return 0;
    n = (size_t)(e - p) < tcap ? (size_t)(e - p) : tcap - 1;
    memcpy(token, p, n);
    token[n] = 0;
    p = e + 1;
    e = p < end ? memchr(p, '\n', (size_t)(end - p)) : 0;
    if (!e) return 0;
    n = (size_t)(e - p) < vcap ? (size_t)(e - p) : vcap - 1;
    memcpy(value, p, n);
    value[n] = 0;
    return e + 1;
}

int upfile_code_bits(int levels) {
    if (levels < 3) return 1;
    if (levels < 5) return 2;
    if (levels < 9) return 3;
    if (levels < 17) return 4;
    if (levels < 33) return 5;
    return 6;
}

void upfile_code_pack(const UpFile *u, const int *levels, unsigned char *code, int bytes) {
    int t, bit = 0, b;
    memset(code, 0, (size_t)bytes);
    for (t = 0; t < u->types; t++) {
        int nb = upfile_code_bits(u->type_levels[t]), v = levels ? levels[t] : 0;
        if (bit + nb > 8 * bytes) break;
        for (b = 0; b < nb; b++, bit++) code[bit / 8] |= (unsigned char)(((v >> b) & 1) << (bit % 8));
    }
}

int upfile_code_unpack(const UpFile *u, const unsigned char *code, int bytes, int *levels) {
    int t, bit = 0, b;
    for (t = 0; t < u->types; t++) {
        int nb = upfile_code_bits(u->type_levels[t]), v = 0, top = u->type_levels[t] - 1 > 0 ? u->type_levels[t] - 1 : 0;
        if (bit + nb > 8 * bytes) break;
        for (b = 0; b < nb; b++, bit++) v += ((code[bit / 8] >> (bit % 8)) & 1) << b;
        levels[t] = v > top ? top : v;
    }
    return t;
}
