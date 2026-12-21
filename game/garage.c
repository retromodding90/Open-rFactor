/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The garage (garage.h; spec_garage_moniteur): the garage object built from the vehicle and given back to the
   physics, the track's limits, the rules, the texts, the .svm files, the monitor's object, and what the harness reads.
   The rest is in garage_setups.c (the setups' folders and files, the network's, the favourites) and garage_monitor.c
   (the monitor's screen); garage_internal.h is what they share. */
#include "garage.h"

#include "common.h"
#include "fsutil.h"
#include "glview.h"
#include "lang.h"
#include "physics.h"
#include "plat.h"
#include "settings.h"
#include "ui.h"
#include "upfile.h"
#include "weather.h"

#include <math.h>
#include <stdarg.h>
#include <strings.h>

#include "garage_internal.h"

const GenDef k_gen[GEN_N] = {
    {"GENERAL", "Fuel", "FUELLEVEL"},
    {"GENERAL", "FrontTireCompound", "FRONTTIRECOMPOUND"},
    {"GENERAL", "RearTireCompound", "REARTIRECOMPOUND"},
    {"GENERAL", "CGRight", "WEIGHTLATERAL"},
    {"GENERAL", "CGRear", "WEIGHTDISTRIB"},
    {"GENERAL", "Wedge", "WEIGHTWEDGE"},
    {"SUSPENSION", "FrontAntiSway", "FRONTANTISWAY"},
    {"SUSPENSION", "RearAntiSway", "REARANTISWAY"},
    {"SUSPENSION", "FrontToeIn", "FRONTTOEIN"},
    {"SUSPENSION", "RearToeIn", "REARTOEIN"},
    {"LEFTFENDER", "FenderFlare", "LEFTFENDERFLARE"},
    {"RIGHTFENDER", "FenderFlare", "RIGHTFENDERFLARE"},
    {"SUSPENSION", "LeftCaster", "LEFTCASTER"},
    {"SUSPENSION", "RightCaster", "RIGHTCASTER"},
    {"SUSPENSION", "LeftTrackBar", "LEFTTRACKBAR"},
    {"SUSPENSION", "RightTrackBar", "RIGHTTRACKBAR"},
    {"SUSPENSION", "Front3rdPacker", "FRONT3RDPACKERS"},
    {"SUSPENSION", "Front3rdSpring", "FRONT3RDSPRING"},
    {"SUSPENSION", "Front3rdSlowBump", "FRONT3RDSLOWBUMP"},
    {"SUSPENSION", "Front3rdFastBump", "FRONT3RDFASTBUMP"},
    {"SUSPENSION", "Front3rdSlowRebound", "FRONT3RDSLOWREBOUND"},
    {"SUSPENSION", "Front3rdFastRebound", "FRONT3RDFASTREBOUND"},
    {"SUSPENSION", "Rear3rdPacker", "REAR3RDPACKERS"},
    {"SUSPENSION", "Rear3rdSpring", "REAR3RDSPRING"},
    {"SUSPENSION", "Rear3rdSlowBump", "REAR3RDSLOWBUMP"},
    {"SUSPENSION", "Rear3rdFastBump", "REAR3RDFASTBUMP"},
    {"SUSPENSION", "Rear3rdSlowRebound", "REAR3RDSLOWREBOUND"},
    {"SUSPENSION", "Rear3rdFastRebound", "REAR3RDFASTREBOUND"},
    {"FRONTWING", "FW", "FRONTWING"},
    {"REARWING", "RW", "REARWING"},
    {"BODYAERO", "Radiator", "RADIATOR"},
    {"BODYAERO", "BrakeDuct", "BRAKEDUCTS"},
    {"CONTROLS", "RearBrake", "BRAKEBALANCE"},
    {"CONTROLS", "BrakePressure", "BRAKEPRESSURE"},
    {"CONTROLS", "HandbrakePress", "HANDBRAKEPRESSURE"},
    {"CONTROLS", "SteerLock", "STEERLOCK"},
    {"DRIVELINE", "DiffPump", "DIFFPUMP"},
    {"DRIVELINE", "DiffPower", "DIFFPOWER"},
    {"DRIVELINE", "DiffCoast", "DIFFCOAST"},
    {"DRIVELINE", "DiffPreload", "DIFFPRELOAD"},
    {"DRIVELINE", "RearSplit", "TORQUESPLIT"},
    {"ENGINE", "RevLimit", "REVLIMITER"},
    {"ENGINE", "EngineBoost", "ENGINEMAP"},
    {"ENGINE", "EngineBrakingMap", "ENGINEBRAKEMAP"},
    {"DRIVELINE", "FinalDrive", "GEARFINAL"},
    {"DRIVELINE", "Reverse", "GEARREVERSE"},
    {"DRIVELINE", "Gear1", "GEARONE"},
    {"DRIVELINE", "Gear2", "GEARTWO"},
    {"DRIVELINE", "Gear3", "GEARTHREE"},
    {"DRIVELINE", "Gear4", "GEARFOUR"},
    {"DRIVELINE", "Gear5", "GEARFIVE"},
    {"DRIVELINE", "Gear6", "GEARSIX"},
    {"DRIVELINE", "Gear7", "GEARSEVEN"},
    {"GENERAL", "NumPitstops", "NUMPITSTOPS"},
    {"GENERAL", "Pitstop1", "PITSTOPONE"},
    {"GENERAL", "Pitstop2", "PITSTOPTWO"},
    {"GENERAL", "Pitstop3", "PITSTOPTHREE"},
};

/* Line labels of the monitor pages (UI.OSC), for the harness's page listing. */
static const char *const k_gen_label[GEN_N] = {
    "STARTING FUEL", "TIRE COMPOUND", "REAR TIRE COMPOUND", "LATERAL (L:R)", "DISTRIBUTION (F:R)", "WEDGE",
    "FRONT ANTI-ROLL BAR", "REAR ANTI-ROLL BAR", "FRONT TOE IN", "REAR TOE IN", "FENDER FLARE (L)", "FENDER FLARE (R)",
    "CASTER (L)", "CASTER (R)", "TRACK BAR (L)", "TRACK BAR (R)", "FRONT 3RD PACKERS", "FRONT 3RD SPRING",
    "FRONT 3RD SLOW BUMP", "FRONT 3RD FAST BUMP", "FRONT 3RD SLOW REBOUND", "FRONT 3RD FAST REBOUND", "REAR 3RD PACKERS",
    "REAR 3RD SPRING", "REAR 3RD SLOW BUMP", "REAR 3RD FAST BUMP", "REAR 3RD SLOW REBOUND", "REAR 3RD FAST REBOUND",
    "FRONT DOWNFORCE", "REAR DOWNFORCE", "GRILLE TAPE", "BRAKE DUCT SIZE", "BRAKE BIAS (F:R)", "BRAKE PRESSURE",
    "HANDBRAKE PRESSURE", "STEERING LOCK", "PUMP", "POWER", "COAST", "PRELOAD", "TORQUE SPLIT (F:R)", "REV LIMIT",
    "BOOST MAPPING", "ENGINE BRAKE MAP", "FINAL", "REVERSE", "1st GEAR", "2nd GEAR", "3rd GEAR", "4th GEAR",
    "5th GEAR", "6th GEAR", "7th GEAR", "NUMBER OF STOPS", "STOP 1", "STOP 2", "STOP 3",
};

static const char *const k_wheel_name[WHEEL_K] = {"Camber", "Pressure", "RideHeight", "Packer", "Spring", "SpringRubber",
                                                  "SlowBump", "FastBump", "SlowRebound", "FastRebound", "BrakeDisc", "BrakePad"};
const char *const k_wheel_gizmo[WHEEL_K] = {"CAMBER", "PRESSURE", "RIDEHEIGHT", "PACKERS", "SPRING", 0,
                                            "SLOWBUMP", "FASTBUMP", "SLOWREBOUND", "FASTREBOUND", "BRAKEDISC", 0};
static const char *const k_wheel_label[WHEEL_K] = {"CAMBER", "TIRE PRESSURE", "RIDE HEIGHT", "PACKERS", "SPRING RATE", "SPRING RUBBER",
                                                   "SLOW BUMP", "FAST BUMP", "SLOW REBOUND", "FAST REBOUND", "BRAKE DISC", "BRAKE PAD"};
static const char *const k_corner_sec[4] = {"FRONTLEFT", "FRONTRIGHT", "REARLEFT", "REARRIGHT"};
const char *const k_corner_gizmo[4] = {"FL", "FR", "RL", "RR"};

static void veh_read(Veh *v) {
    v->rules = (int)phys_hdv("GENERAL", "Rules", 0, 0);
    v->flags = (int)phys_hdv("GENERAL", "GarageDisplayFlags", 0, 0);
    v->sym = phys_hdv("GENERAL", "Symmetric", 0, 1.0f) != 0.0f;
    v->wedge_pushrod = phys_hdv("GENERAL", "WedgePushrod", 0, 0);
    v->slow_fast = phys_hdv("SUSPENSION", "ApplySlowToFastDampers", 0, 0) != 0.0f;
    v->limit_fast = phys_hdv("SUSPENSION", "LimitFastDampers", 0, 1.0f) != 0.0f;
    v->spring_arb = phys_hdv("SUSPENSION", "SpringBasedAntiSway", 0, 0) != 0.0f;
    v->no_arb = phys_hdv("SUSPENSION", "AllowNoAntiSway", 0, 0) != 0.0f;
    v->allow_gears = phys_hdv("DRIVELINE", "AllowGearingChanges", 0, 1.0f) != 0.0f;
    v->allow_final = phys_hdv("DRIVELINE", "AllowFinalDriveChanges", 0, 1.0f) != 0.0f;
    v->forward = (int)phys_hdv("DRIVELINE", "ForwardGears", 0, 5);
    if (v->forward > PHYS_GEARS_MAX) v->forward = PHYS_GEARS_MAX;
    v->compound_restr = (int)phys_hdv("PITMENU", "CompoundRestrictions", 0, 0);
    v->rev_ok = phys_engine("RevLimitAvailable", 0, 1.0f) != 0.0f;
}
static const char *const k_limit_keys[L_DAMP] = {"MinRearSpoilerAngle", "MaxRearSpoilerAngle", "MinRearSpring", "MaxRearWeight",
                                                  "MaxFuelCapacity", "FinalDriveRatio"};
static const char *const k_damp_keys[4] = {"SlowBump", "FastBump", "SlowRebound", "FastRebound"};

Trk g_trk;

char *trim(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    if (*s == '"') {
        s++;
        e = strchr(s, '"');
        if (e) *e = 0;
    }
    return s;
}

/* A comment starts at // outside quotes. */
void cut_comment(char *line) {
    int quoted = 0;
    char *p;
    for (p = line; *p; p++) {
        if (*p == '"') quoted = !quoted;
        if (!quoted && p[0] == '/' && p[1] == '/') {
            *p = 0;
            return;
        }
    }
}

/* The file named like base with another extension, in base's folder, without the case. */
static int sibling_file(const char *base, const char *ext, char *out, size_t cap) {
    char dir[PATH_CAP], stem[128], want[160], *names = 0;
    const char *slash = strrchr(base, '/'), *dot;
    int n, i, found = 0;
    const char *p;
    if (!slash) slash = strrchr(base, '\\');
    str_copy(stem, sizeof(stem), slash ? slash + 1 : base);
    dot = strrchr(stem, '.');
    if (dot) stem[dot - stem] = 0;
    snprintf(want, sizeof(want), "%s%s", stem, ext);
    parent_of(base, dir, sizeof(dir));
    n = dir_list(dir, &names);
    for (i = 0, p = names; i < n && p; i++, p += strlen(p) + 1) {
        if (strcasecmp(p, want) == 0) {
            snprintf(out, cap, "%s/%s", dir, p);
            found = 1;
            break;
        }
    }
    free(names);
    return found;
}

static void title_case(char *t);

/* A track's name in the game's list when its GDB has no SettingsFolder: the GDB's file name in capitals. */
void track_name(const char *gdb, char *out, size_t cap) {
    const char *s = strrchr(gdb, '/'), *b = strrchr(gdb, '\\');
    char *p;
    if (b > s) s = b;
    str_copy(out, cap, s ? s + 1 : gdb);
    p = strrchr(out, '.');
    if (p) *p = 0;
    for (p = out; *p; p++) *p = (char)toupper((unsigned char)*p);
}

/* A Settings folder's name as the game makes it from the track's key: in title case, then through the dictionary (the
   real game's folders: "Brianza_Jr" for Brianza_JR). */
void folder_name(const char *key, char *out, size_t cap) {
    char t[96];
    str_copy(t, sizeof(t), key);
    title_case(t);
    str_copy(out, cap, lang_tr(t));
}

void trk_sync(void) {
    const char *gdb = phys_track_gdb();
    uint8_t *data = 0;
    size_t size = 0;
    if (g_trk.read && strcmp(gdb, g_trk.gdb) == 0) return;
    if (phys_work_is_private()) {
        /* a thread that prepares a car reads the track's values, never sets them: its load is given up */
        phys_work_refuse();
        return;
    }
    memset(&g_trk, 0, sizeof(g_trk));
    str_copy(g_trk.gdb, sizeof(g_trk.gdb), gdb);
    g_trk.read = 1;
    g_trk.road = 1;
    g_trk.fuel_mult = 1.0;
    if (!gdb[0] || !read_file(gdb, &data, &size)) return;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    {
        const char *p = (const char *)data;
        char line[320];
        while (*p) {
            char *eq, *key, *val;
            int k;
            p = text_next_line(p, line, sizeof(line));
            cut_comment(line);
            eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            key = trim(line);
            val = trim(eq + 1);
            if (strcasecmp(key, "SettingsFolder") == 0 && !g_trk.key[0]) {
                str_copy(g_trk.key, sizeof(g_trk.key), val);
            } else if (strcasecmp(key, "SettingsCopy") == 0 && g_trk.copies < 8) {
                str_copy(g_trk.copy[g_trk.copies++], sizeof(g_trk.copy[0]), val);
            } else if (strcasecmp(key, "TrackType") == 0) {
                static const char *const ovals[5] = {"superspeedway oval", "speedway", "speedway oval", "short track", "short track oval"};
                g_trk.road = 1;
                for (k = 0; k < 5; k++) {
                    if (strcasecmp(val, ovals[k]) == 0) g_trk.road = 0;
                }
            } else if (strcasecmp(key, "PlayerFuelMult") == 0) {
                g_trk.fuel_mult = atof(val);
            } else if (strcasecmp(key, "FreeSettings") == 0) {
                g_trk.free_settings = atof(val);
                g_trk.have_free = 1;
            } else if (strcasecmp(key, "ParcFerme") == 0) {
                g_trk.parc_ferme = atof(val);
                g_trk.have_parc = 1;
            } else {
                for (k = 0; k < L_DAMP; k++) {
                    if (strcasecmp(key, k_limit_keys[k]) == 0 && !g_trk.has[k]) {
                        g_trk.has[k] = 1;
                        g_trk.lim[k] = atof(val);
                    }
                }
                for (k = 0; k < 16; k++) {
                    char name[48];
                    snprintf(name, sizeof(name), "%s%s%s", (k & 1) ? "Max" : "Min", (k & 8) ? "Rear" : "Front", k_damp_keys[(k >> 1) & 3]);
                    if (strcasecmp(key, name) == 0 && !g_trk.has[L_DAMP + k]) {
                        g_trk.has[L_DAMP + k] = 1;
                        g_trk.lim[L_DAMP + k] = atof(val);
                    }
                }
            }
        }
    }
    free(data);
    if (!g_trk.key[0]) track_name(gdb, g_trk.key, sizeof(g_trk.key));
    folder_name(g_trk.key, g_trk.folder, sizeof(g_trk.folder));
    {
        /* FuelUse of the track's AIW, the "lap length" of the fuel estimate (spec_stands 3.1). */
        char aiw[320];
        if (sibling_file(gdb, ".aiw", aiw, sizeof(aiw)) && read_file(aiw, &data, &size)) {
            const char *p;
            char line[256];
            size_t k;
            data = xrealloc(data, size + 1);
            /* NUL bytes in the header comment (twelve installed AIW) read as blanks, as track.c reads them. */
            for (k = 0; k < size; k++) {
                if (!data[k]) data[k] = ' ';
            }
            data[size] = 0;
            for (p = (const char *)data; *p;) {
                char *s;
                p = text_next_line(p, line, sizeof(line));
                s = trim(line);
                if (strncasecmp(s, "FuelUse=", 8) == 0) {
                    g_trk.fuel_use = atof(s + 8);
                    break;
                }
            }
            free(data);
        }
    }
}

/* ---------- number texts as the game prints them (spec 2.2) ---------- */

/* "%d" of a double: the x87 conversion to the nearest, ties to even. */
int dint(double v) {
    return (int)rint(v);
}

/* "%<width>.<dec>f" as the game's CRT prints it: a value exactly halfway rounds away from zero (5.125 -> 5.13).
   newlib rounds those ties to even, so the digits come from a longer expansion and are rounded here. */
static void ffix(char *out, size_t cap, double v, int dec, int width) {
    char buf[160], digits[160], res[160];
    const char *dot;
    int neg = signbit(v) != 0, ip, len = 0, r = 0, k;
    if (!isfinite(v)) {
        snprintf(out, cap, "%*.*f", width, dec, v);
        return;
    }
    snprintf(buf, sizeof(buf), "%.*f", dec + 24, fabs(v));
    dot = strchr(buf, '.');
    if (!dot) {
        snprintf(out, cap, "%*.*f", width, dec, v);
        return;
    }
    ip = (int)(dot - buf);
    for (k = 0; k < ip; k++) digits[len++] = buf[k];
    for (k = 0; k < dec; k++) digits[len++] = dot[1 + k];
    if (dot[1 + dec] >= '5') {
        for (k = len - 1; k >= 0; k--) {
            if (digits[k] == '9') {
                digits[k] = '0';
            } else {
                digits[k]++;
                break;
            }
        }
        if (k < 0) {
            memmove(digits + 1, digits, (size_t)len);
            digits[0] = '1';
            len++;
            ip++;
        }
    }
    if (neg) res[r++] = '-';
    for (k = 0; k < ip; k++) res[r++] = digits[k];
    if (dec > 0) {
        res[r++] = '.';
        for (k = 0; k < dec; k++) res[r++] = digits[ip + k];
    }
    res[r] = 0;
    snprintf(out, cap, "%*s", width, res);
}

/* Appends a fixed-point number then a suffix. */
static void ffix_cat(char *out, size_t cap, double v, int dec, int width, const char *suffix) {
    char num[64];
    ffix(num, sizeof(num), v, dec, width);
    snprintf(out, cap, "%s%s", num, suffix);
}

/* The game's title case of a settings folder: the first character in capitals, then each character after an ASCII
   letter in small letters and each one after anything else in capitals (ASCII letters only). */
static void title_case(char *t) {
    unsigned char *p = (unsigned char *)t;
    if (!p || !*p) return;
    if (*p >= 'a' && *p <= 'z') *p = (unsigned char)(*p - 32);
    for (p++; *p; p++) {
        int prev_letter = (p[-1] >= 'a' && p[-1] <= 'z') || (p[-1] >= 'A' && p[-1] <= 'Z');
        if (prev_letter && *p >= 'A' && *p <= 'Z') *p = (unsigned char)(*p + 32);
        else if (!prev_letter && *p >= 'a' && *p <= 'z') *p = (unsigned char)(*p - 32);
    }
}

/* The number, a space and the unit through the dictionary (the garage's units; spec_langue 2.6). */
void ffix_unit(char *out, size_t cap, double v, int dec, int width, const char *unit) {
    char num[64];
    ffix(num, sizeof(num), v, dec, width);
    snprintf(out, cap, "%s %s", num, lang_tr(unit));
}

/* ---------- building the object from the vehicle, and giving it back to the physics ---------- */

/* The object's index of forward gear n (1..PHYS_GEARS_MAX), and the gear of an index (0: not a forward gear). */
int gear_idx(int n) {
    return n <= 7 ? G_GEAR1 + n - 1 : G_GEAR8 + n - 8;
}

int gear_no(int idx) {
    if (idx >= G_GEAR1 && idx < G_GEAR1 + 7) return idx - G_GEAR1 + 1;
    if (idx >= G_GEAR8 && idx < SET_ALL) return idx - G_GEAR8 + 8;
    return 0;
}

static void key_of(int idx, int alt, char *key, size_t cap) {
    if (idx >= G_GEAR8) {
        snprintf(key, cap, "DRIVELINE.Gear%d", gear_no(idx));
    } else if (idx < GEN_N) {
        if (alt) snprintf(key, cap, "SUSPENSION.%sFenderFlare", idx == G_LFLARE ? "Left" : "Right");
        else snprintf(key, cap, "%s.%s", k_gen[idx].sec, k_gen[idx].name);
    } else {
        int w = (idx - GEN_N) / WHEEL_K, k = (idx - GEN_N) % WHEEL_K;
        snprintf(key, cap, "%s.%s", k_corner_sec[w], k_wheel_name[k]);
    }
}

/* The physics' setting of an index: factory (as read) or current. The two fender lines ([LEFTFENDER] FenderFlare and
   [SUSPENSION] LeftFenderFlare) write the same setting, the one read last wins (spec 1.3). */
static const PhysSetting *phys_get(int idx, int factory) {
    char key[64];
    const PhysSetting *a, *b;
    key_of(idx, 0, key, sizeof(key));
    a = factory ? phys_setting_factory(key) : phys_setting_find(key);
    if (idx == G_LFLARE || idx == G_RFLARE) {
        key_of(idx, 1, key, sizeof(key));
        b = factory ? phys_setting_factory(key) : phys_setting_find(key);
        if (b && (!a || b > a)) return b;
    }
    return a;
}

/* Angles are read in radians, the rev limit in rad/s (spec 1.1); the texts convert back. */
static double unit_factor(int idx) {
    if (idx == G_FTOE || idx == G_RTOE || idx == G_LCASTER || idx == G_RCASTER || idx == G_STEER) return GAR_PI / 180.0;
    if (idx >= GEN_N && idx < SET_N && (idx - GEN_N) % WHEEL_K == W_CAMBER) return GAR_PI / 180.0;
    if (idx == G_REV) return GAR_PI / 30.0;
    return 1.0;
}

int is_gear(int idx) {
    return gear_no(idx) > 0;
}

/* Every one of the 105 settings exists: a range missing from the files is one step of value 0, present (spec 1.1);
   the torque split without its range is 0.5. Gears past ForwardGears are absent (the engine's gears 8 and up too);
   AllowGearingChanges and AllowFinalDriveChanges lock the gears and the final drive. */
static void gar_from_phys(Garage *g, const Veh *v, int factory) {
    const PhysSetting *rev = phys_get(G_REVERSE, factory);
    int i;
    memset(g, 0, sizeof(*g));
    for (i = 0; i < SET_ALL; i++) {
        GSet *s = &g->s[i];
        const PhysSetting *p = phys_get(i, factory);
        double f = unit_factor(i);
        s->present = 1;
        s->count = 1;
        if (p) {
            s->min = p->dbase * f;
            s->step = p->dstep * f;
            s->count = p->count < 1 ? 1 : p->count;
            s->cur = p->setting < 0 ? 0 : p->setting >= s->count ? s->count - 1 : p->setting;
        } else if (i == G_SPLIT) {
            s->min = 0.5;
        }
        if (is_gear(i)) {
            s->present = gear_no(i) <= v->forward;
            s->locked = !v->allow_gears;
            if (!p && rev) s->count = rev->count < 1 ? 1 : rev->count;
        } else if (i == G_REVERSE) {
            s->locked = !v->allow_gears;
        } else if (i == G_FINAL) {
            s->locked = !v->allow_final;
        }
        s->factory = s->cur;
    }
    g->symmetric = v->sym;
    g->custom = 1;
    for (i = 0; i < 4; i++) g->basic[i] = 0.5;
}

/* The physics takes the steps of the object through the phys_setting_* API. */
static void push_phys(const Garage *g) {
    int i, alt;
    for (i = 0; i < SET_ALL; i++) {
        for (alt = 0; alt < ((i == G_LFLARE || i == G_RFLARE) ? 2 : 1); alt++) {
            char key[64];
            PhysSetting *p;
            key_of(i, alt, key, sizeof(key));
            p = phys_setting_find(key);
            if (!p) continue;
            p->setting = g->s[i].cur < 0 ? 0 : g->s[i].cur >= p->count ? p->count - 1 : g->s[i].cur;
        }
    }
}

/* ---------- rules (spec 3) ---------- */

double gval(const GSet *s) {
    return s->min + s->step * (double)s->cur;
}

double gval_at(const GSet *s, int c) {
    return s->min + s->step * (double)c;
}

int clampc(const GSet *s, int c) {
    return c < 0 ? 0 : c >= s->count ? s->count - 1 : c;
}

/* Gear n (1..7, the engine's up to PHYS_GEARS_MAX) strictly between its neighbours (spec 3.3). */
static void gear_order(Garage *g, int n) {
    GSet *s = &g->s[gear_idx(n)];
    int k;
    if (!s->present) return;
    for (k = n + 1; k <= PHYS_GEARS_MAX; k++) {
        const GSet *nx = &g->s[gear_idx(k)];
        if (!nx->present) continue;
        if (s->cur >= nx->cur) s->cur = nx->cur - 1 < 0 ? 0 : nx->cur - 1;
        break;
    }
    if (n > 1) {
        const GSet *pv = &g->s[gear_idx(n - 1)];
        if (s->cur <= pv->cur) s->cur = pv->cur + 1 > s->count - 1 ? s->count - 1 : pv->cur + 1;
    }
}

/* Slow and fast dampers (spec 3.4): pairs of each wheel and of the third springs. */
static void damper_rules(Garage *g, const Veh *v, int changed) {
    int u, pr;
    for (u = 0; u < 6; u++) {
        for (pr = 0; pr < 2; pr++) {
            int si, fi, fixed = 0;
            GSet *slow, *fast;
            if (u < 4) {
                si = WIDX(u, pr ? W_SREB : W_SBUMP);
                fi = WIDX(u, pr ? W_FREB : W_FBUMP);
            } else {
                int base = u == 4 ? G_F3RD : G_R3RD;
                si = base + (pr ? T_SREB : T_SBUMP);
                fi = base + (pr ? T_FREB : T_FBUMP);
            }
            slow = &g->s[si];
            fast = &g->s[fi];
            if (v->slow_fast) {
                if (slow->count == fast->count) fast->cur = slow->cur;
                continue;
            }
            if (!v->limit_fast) continue;
            while (gval(fast) > 1.0001 * gval(slow)) {
                if (changed == si) {
                    if (fast->cur <= 0) break;
                    fast->cur--;
                } else {
                    if (slow->cur >= slow->count - 1) break;
                    slow->cur++;
                }
                fixed = 1;
            }
            if (fixed && u < 4 && g->symmetric) {
                GSet *os = &g->s[si + ((u ^ 1) - u) * WHEEL_K], *of = &g->s[fi + ((u ^ 1) - u) * WHEEL_K];
                if (os->count == slow->count) os->cur = slow->cur;
                if (of->count == fast->count) of->cur = fast->cur;
            }
        }
    }
}

/* Final drive ratio of a step, bevel included (0 without teeth). */
static double final_ratio(int c) {
    int a = 0, b = 0, bi = 0, bo = 0;
    phys_final_teeth(c, &a, &b);
    phys_bevel_teeth(&bi, &bo);
    return a > 0 && bi > 0 ? ((double)b * (double)bo) / ((double)a * (double)bi) : 0;
}

/* Overall ratio of a gear step with a final drive step (spec 2.3, rapports). */
double overall_ratio(int gear, int fin) {
    int a = 0, b = 0, fa = 0, fb = 0, bi = 0, bo = 0;
    double den;
    phys_gear_teeth(gear, &a, &b);
    phys_final_teeth(fin, &fa, &fb);
    phys_bevel_teeth(&bi, &bo);
    den = (double)bi * (double)fa * (double)a;
    return den != 0 ? ((double)bo * (double)b * (double)fb) / den : 0;
}

/* Stock car rules (spec 3.6), Rules=1. */
static void stock_car(Garage *g, const Veh *v, int changed) {
    GSet *fl = &g->s[WIDX(0, W_RIDE)], *fr = &g->s[WIDX(1, W_RIDE)], *rl = &g->s[WIDX(2, W_RIDE)], *rr = &g->s[WIDX(3, W_RIDE)];
    int c, w, k;
    if (v->rules != 1) return;
    if (g_trk.has[L_MINRW]) {
        GSet *s = &g->s[G_RW];
        while (gval(s) <= g_trk.lim[L_MINRW] && s->cur < s->count - 1) s->cur++;
    }
    if (g_trk.has[L_MAXRW]) {
        GSet *s = &g->s[G_RW];
        while (gval(s) >= g_trk.lim[L_MAXRW] && s->cur > 0) s->cur--;
    }
    if (g_trk.has[L_MINRSPRING]) {
        for (w = 2; w < 4; w++) {
            GSet *s = &g->s[WIDX(w, W_SPRING)];
            while (gval(s) <= g_trk.lim[L_MINRSPRING] && s->cur < s->count - 1) s->cur++;
        }
    }
    for (k = 0; k < 16; k++) {
        if (!g_trk.has[L_DAMP + k]) continue;
        for (w = (k & 8) ? 2 : 0; w < ((k & 8) ? 4 : 2); w++) {
            GSet *s = &g->s[WIDX(w, W_SBUMP + ((k >> 1) & 3))];
            if (k & 1) {
                while (gval(s) >= g_trk.lim[L_DAMP + k] && s->cur > 0) s->cur--;
            } else {
                while (gval(s) <= g_trk.lim[L_DAMP + k] && s->cur < s->count - 1) s->cur++;
            }
        }
    }
    if (g_trk.has[L_MAXRWEIGHT]) {
        GSet *s = &g->s[G_CGREAR];
        while (gval(s) >= g_trk.lim[L_MAXRWEIGHT] && s->cur > 0) s->cur--;
    }
    if (g_trk.has[L_MAXFUEL]) {
        GSet *s = &g->s[G_FUEL];
        while (s->count > 1 && gval_at(s, s->count - 1) >= g_trk.lim[L_MAXFUEL]) s->count--;
        s->cur = clampc(s, s->cur);
        s->factory = clampc(s, s->factory);
    }
    if (g_trk.has[L_FINAL]) {
        GSet *s = &g->s[G_FINAL];
        double best = 1e300;
        int pick = s->cur;
        for (c = 0; c < s->count; c++) {
            double d = fabs(final_ratio(c) - g_trk.lim[L_FINAL]);
            if (d < best) {
                best = d;
                pick = c;
            }
        }
        s->cur = pick;
    }
    {
        /* The front right ride height follows the three others: FL - RL + RR, the nearest step. */
        double target = gval(fl) - gval(rl) + gval(rr), best = 1e300;
        int pick = fr->cur;
        for (c = 0; c < fr->count; c++) {
            double d = fabs(gval_at(fr, c) - target);
            if (d < best) {
                best = d;
                pick = c;
            }
        }
        fr->cur = pick;
    }
    if (!g_trk.road) {
        while (gval(rr) < SIX_INCHES && rr->cur < rr->count - 1) rr->cur++;
        g->s[G_FCOMP].cur = 0;
        g->s[G_RCOMP].cur = 0;
    } else if (gval(rl) < SIX_INCHES && gval(rr) < SIX_INCHES) {
        GSet *t = changed == WIDX(2, W_RIDE) ? rl : changed == WIDX(3, W_RIDE) ? rr : (gval(rl) > gval(rr) ? rl : rr);
        while (gval(t) < SIX_INCHES && t->cur < t->count - 1) t->cur++;
    }
}

/* The rules after a change of `changed`, or all of them at a reading (changed < 0): gear order, dampers, compounds,
   stock car, then a locked or absent setting back to its factory step (spec 3.3 to 3.7). */
void rules(Garage *g, const Veh *v, int changed) {
    int i;
    if (changed < 0) {
        for (i = 1; i <= PHYS_GEARS_MAX; i++) gear_order(g, i);
    } else if (is_gear(changed)) {
        gear_order(g, gear_no(changed));
    }
    damper_rules(g, v, changed);
    if (v->compound_restr & 2) {
        if (changed == G_RCOMP) g->s[G_FCOMP].cur = clampc(&g->s[G_FCOMP], g->s[G_RCOMP].cur);
        else if (changed == G_FCOMP || changed < 0) g->s[G_RCOMP].cur = clampc(&g->s[G_RCOMP], g->s[G_FCOMP].cur);
    }
    stock_car(g, v, changed);
    for (i = 0; i < SET_ALL; i++) {
        GSet *s = &g->s[i];
        if ((changed < 0 || i == changed) && (s->locked || !s->present)) s->cur = s->factory;
    }
}

static int custom_exempt(int idx) {
    return idx == G_FUEL || idx == G_FCOMP || idx == G_RCOMP || (idx >= G_STOPS && idx <= G_STOP1 + 2);
}

/* One change of a setting (spec 3.1): bounded, rules, the symmetric copies, rules again. */
void change(Garage *g, const Veh *v, int idx, int step) {
    static int before[SET_ALL];
    GSet *s = &g->s[idx];
    int old = s->cur, i, others = 0;
    for (i = 0; i < SET_ALL; i++) before[i] = g->s[i].cur;
    s->cur = clampc(s, step);
    if (g->symmetric) {
        rules(g, v, idx);
        if (idx >= GEN_N && idx < SET_N) {
            int w = (idx - GEN_N) / WHEEL_K, k = (idx - GEN_N) % WHEEL_K;
            GSet *o = &g->s[WIDX(w ^ 1, k)];
            if (o->count == s->count) o->cur = s->cur;
        } else {
            static const int left[3] = {G_LFLARE, G_LCASTER, G_LTRACK};
            for (i = 0; i < 3; i++) {
                GSet *l = &g->s[left[i]], *r = &g->s[left[i] + 1];
                if (l->count != r->count) continue;
                if (idx == left[i]) r->cur = l->cur;
                else l->cur = r->cur;
            }
        }
    }
    rules(g, v, idx);
    if (s->cur != old) {
        g->modified = 1;
        if (!custom_exempt(idx)) g->custom = 1;
    }
    for (i = 0; i < SET_ALL; i++) {
        if (i != idx && g->s[i].cur != before[i]) others = 1;
    }
    if (others) g->modified = g->custom = 1;
}

/* ---------- the monitor's garage object and its state ---------- */

Garage g_gar;
Veh g_garage_veh;
int g_ready;
int g_gear_top; /* the first gear the page's gear spinners show, less one (gear_top) */
int g_dirty = 1;
unsigned char g_live[SET_ALL];
char g_txt[SET_ALL][40];
int g_units, g_damper, g_speed, g_rel, g_horiz;
int g_drive; /* 0 rear, 1 four, 2 front wheel drive */
static double g_lpl; /* laps per litre (spec 2.3) */
int g_fixed, g_parc, g_free_mask;
/* The game's garage lock (set when a session starts): a server with Fixed Setups, a client holding the server's fixed
   setup (its text, the received message's in the game: NetComm+0x7E44). */
int g_net_fixed_rule;
char *g_fixed_text;
int g_garage_driving; /* the player's car is out of the garage (garage_frame): a setup given now waits for its next preparation */
char g_cur_name[128]; /* "" for <Factory Defaults> */
char g_garage_root[PATH_CAP], g_userdir[PATH_CAP];
char g_garage_veh_path[PATH_CAP], g_veh_class[96];
char g_up_type[32][48];
int g_up_levels[32], g_up_n;
double g_tyre_t[4][3], g_tyre_p[4];
double g_water_t, g_oil_t; /* the recorded water and oil temperatures, deg C */
char g_garage_message[64];

int restricted(void) {
    return g_fixed || g_parc;
}

/* Fixed setup or parc ferme: only the FreeSettings (spec 3.8). */
static int context_allows(int idx) {
    int m = g_free_mask;
    if (!restricted()) return 1;
    if (idx >= GEN_N) return 0;
    switch (idx) {
    case G_STEER: return (m & 1) != 0;
    case G_BPRESS:
    case G_HBPRESS: return (m & 2) != 0;
    case G_FUEL: return (m & 4) != 0;
    case G_STOPS:
    case G_STOP1:
    case G_STOP1 + 1:
    case G_STOP1 + 2: return (m & 8) != 0;
    case G_FCOMP:
    case G_RCOMP: return (m & 16) != 0;
    case G_BIAS: return (m & 32) != 0;
    case G_FW: return (m & 64) != 0;
    case G_REV:
    case G_BOOST:
    case G_EBMAP: return (m & 128) != 0;
    default: return 0;
    }
}

/* A neighbour step survives the rules (spec 3.9): cran - 1 and cran + 1, every step for the compounds. */
static int survives(const Garage *g, const Veh *v, int idx) {
    static Garage t;
    const GSet *s = &g->s[idx];
    int c, lo = s->cur - 1, hi = s->cur + 1;
    if (idx == G_FCOMP || idx == G_RCOMP) {
        lo = 0;
        hi = s->count - 1;
    }
    for (c = lo; c <= hi; c++) {
        if (c == s->cur || c < 0 || c >= s->count) continue;
        t = *g;
        change(&t, v, idx, c);
        if (t.s[idx].cur != s->cur) return 1;
    }
    return 0;
}

/* ---------- texts (spec 2) ---------- */

static void length_text(char *out, size_t cap, double m, int dec_metric, int dec_imp) {
    if (g_units) ffix_unit(out, cap, m * 100.0 * 0.3937007874, dec_imp, 0, "in");
    else ffix_unit(out, cap, m * 100.0, dec_metric, 0, "cm");
}

/* Composed units: each part through the dictionary ("lbs" "/" "in", "N" "/" "mm"...). */
static void rate_text(char *out, size_t cap, double nm) {
    double nmm = nm * 0.001;
    if (g_units) snprintf(out, cap, "%d %s/%s", dint(nmm * 5.710147155), lang_tr("lbs"), lang_tr("in"));
    else snprintf(out, cap, "%d %s/%s", dint(nmm), lang_tr("N"), lang_tr("mm"));
}

static void damper_text(char *out, size_t cap, const GSet *s) {
    char unit[64];
    if (!g_damper) {
        snprintf(out, cap, "%d", s->cur + 1);
    } else if (g_units) {
        snprintf(unit, sizeof(unit), " %s/%s/%s", lang_tr("lbs"), lang_tr("in"), lang_tr("s"));
        ffix_cat(out, cap, gval(s) * 0.005710147155, 1, 0, unit);
    } else {
        snprintf(out, cap, "%d %s/%s/%s", dint(gval(s)), lang_tr("N"), lang_tr("m"), lang_tr("s"));
    }
}

static void split_text(char *out, size_t cap, double v) {
    char a[32], b[32];
    ffix(a, sizeof(a), 100.0 - 100.0 * v, 1, 4);
    ffix(b, sizeof(b), 100.0 * v, 1, 4);
    snprintf(out, cap, "%s:%s", a, b);
}

static void fuel_text(char *out, size_t cap, double litres, int plus) {
    char num[32], laps[32];
    if (g_units) ffix_cat(num, sizeof(num), litres * 0.2641720373, 1, 4, lang_tr("gal"));
    else snprintf(num, sizeof(num), "%d%s", dint(litres), lang_tr("L"));
    /* "N/A", "lap", "laps" through the dictionary (the .svm the game writes in French says "(30tours )"). */
    if (!(g_lpl > 0)) {
        snprintf(laps, sizeof(laps), "(%s)", lang_tr("N/A"));
    } else {
        int n = (int)(litres * g_lpl);
        if (n == 1) snprintf(laps, sizeof(laps), "(1%s)", lang_tr("lap"));
        else snprintf(laps, sizeof(laps), "(%d%s)", n, lang_tr("laps"));
    }
    snprintf(out, cap, "%s%s %s", plus ? "+" : "", num, laps);
}

static void gear_text(const Garage *g, const Veh *v, int idx, char *out, size_t cap) {
    const GSet *s = &g->s[idx];
    int a = 0, b = 0;
    double r;
    char t1[32], t2[32];
    if (!s->present) {
        str_copy(out, cap, lang_tr("N/A"));
        return;
    }
    phys_gear_teeth(s->cur, &a, &b);
    r = overall_ratio(s->cur, g->s[G_FINAL].cur);
    ffix(t2, sizeof(t2), r, (v->flags & 4) || a == 0 ? 3 : 2, 0);
    if ((v->flags & 4) || a == 0) {
        snprintf(out, cap, "%2d/%2d (%s)", a, b, t2);
    } else {
        ffix(t1, sizeof(t1), (double)b / (double)a, 2, 0);
        snprintf(out, cap, "%s (%s)", t1, t2);
    }
}

static void final_text(const Garage *g, const Veh *v, char *out, size_t cap) {
    int a = 0, b = 0, bi = 0, bo = 0;
    phys_final_teeth(g->s[G_FINAL].cur, &a, &b);
    phys_bevel_teeth(&bi, &bo);
    if (!(v->flags & 4) && a != 0 && bi != 0) ffix_cat(out, cap, ((double)b * (double)bo) / ((double)a * (double)bi), 2, 0, ":1");
    else snprintf(out, cap, "%2d/%2d (%s %2d/%2d)", a, b, lang_tr("bevel"), bi, bo);
}

static void arb_text(const GSet *s, const Veh *v, char *out, size_t cap) {
    double x = gval(s);
    if (v->spring_arb) {
        if ((v->no_arb && s->cur == 0) || x * 0.001 == 0) str_copy(out, cap, lang_tr("Detached"));
        else rate_text(out, cap, x);
    } else {
        if ((v->no_arb && s->cur == 0) || 100.0 * x == 0) str_copy(out, cap, lang_tr("Detached"));
        else if (g_units) ffix_unit(out, cap, 100.0 * x * 0.3937007874, 3, 0, "in");
        else ffix_unit(out, cap, 100.0 * x, 2, 0, "cm");
    }
}

static void wheel_text(const Garage *g, const Veh *v, int idx, char *out, size_t cap) {
    int w = (idx - GEN_N) / WHEEL_K, k = (idx - GEN_N) % WHEEL_K;
    const GSet *s = &g->s[idx];
    double x = gval(s);
    switch (k) {
    case W_CAMBER: ffix_unit(out, cap, x * (180.0 / GAR_PI), 1, 0, "deg"); break;
    case W_PRESS:
        if (g_units) ffix_unit(out, cap, x * 0.1450377377, 1, 0, "psi");
        else snprintf(out, cap, "%d %s", dint(x), lang_tr("kPa"));
        break;
    case W_RIDE: {
        /* Wedge jacks the rear left: the front right and rear left read half of it (spec 2.3). */
        double wp = 0.5 * gval(&g->s[G_WEDGE]) * v->wedge_pushrod;
        if (w == 1) x -= wp;
        else if (w == 2) x += wp;
        length_text(out, cap, x, 1, 3);
        break;
    }
    case W_PACKER:
    case W_DISC: length_text(out, cap, x, 1, 3); break;
    case W_SPRING:
        if (x * 0.001 == 0) str_copy(out, cap, lang_tr("Detached"));
        else rate_text(out, cap, x);
        break;
    case W_RUBBER:
        if (s->cur == 0 || x == 0) str_copy(out, cap, lang_tr("Detached"));
        else rate_text(out, cap, x);
        break;
    case W_PAD: snprintf(out, cap, "%d", s->cur + 1); break;
    default: damper_text(out, cap, s); break;
    }
}

void gtext(const Garage *g, const Veh *v, int idx, char *out, size_t cap) {
    const GSet *s = &g->s[idx];
    double x = gval(s);
    int f = v->flags;
    if (is_gear(idx)) {
        gear_text(g, v, idx, out, cap);
        return;
    }
    if (idx >= GEN_N) {
        wheel_text(g, v, idx, out, cap);
        return;
    }
    if (idx >= G_F3RD && idx < G_R3RD + 6) {
        int t = (idx - G_F3RD) % 6;
        if (t == T_PACKER) length_text(out, cap, x, 1, 3);
        else if (t == T_SPRING) {
            if (x * 0.001 == 0) str_copy(out, cap, lang_tr("Detached"));
            else rate_text(out, cap, x);
        } else {
            damper_text(out, cap, s);
        }
        return;
    }
    if (idx == G_REVERSE) {
        gear_text(g, v, idx, out, cap);
        return;
    }
    switch (idx) {
    case G_FUEL: fuel_text(out, cap, x, 0); break;
    case G_FCOMP:
    case G_RCOMP: {
        /* The compound's name through the dictionary ("Medium" is "Moyen" in the game's French .svm). */
        const char *name = phys_compound_name(s->cur);
        str_copy(out, cap, lang_compound(name && name[0] ? name : "Unknown"));
        break;
    }
    case G_CGRIGHT:
    case G_CGREAR:
    case G_BIAS: split_text(out, cap, x); break;
    case G_WEDGE: ffix_unit(out, cap, x, 2, 0, "turns"); break;
    case G_FARB:
    case G_RARB: arb_text(s, v, out, cap); break;
    case G_FTOE:
    case G_RTOE: ffix_unit(out, cap, x * (180.0 / GAR_PI), 2, 0, "deg"); break;
    case G_LFLARE:
    case G_RFLARE:
        if (f & 128) snprintf(out, cap, "%d", s->cur + 1);
        else length_text(out, cap, x, 1, 2);
        break;
    case G_LCASTER:
    case G_RCASTER:
    case G_STEER: ffix_unit(out, cap, x * (180.0 / GAR_PI), 1, 0, "deg"); break;
    case G_LTRACK:
    case G_RTRACK: length_text(out, cap, x, 1, 3); break;
    case G_FW:
    case G_DUCT:
    case G_PRELOAD:
    case G_BOOST: snprintf(out, cap, "%d", s->cur + 1); break;
    case G_RW:
        if (f & 1) snprintf(out, cap, "%d", s->cur + 1);
        else snprintf(out, cap, "%d %s", dint(x), lang_tr("deg"));
        break;
    case G_RADIATOR:
        if (f & 2) snprintf(out, cap, "%d", s->cur + 1);
        else snprintf(out, cap, "%d%%", dint(100.0 - x));
        break;
    case G_BPRESS:
    case G_HBPRESS:
    case G_PUMP:
    case G_POWER:
    case G_COAST: snprintf(out, cap, "%d%%", dint(100.0 * x)); break;
    case G_SPLIT:
        if (g_drive == 1) split_text(out, cap, x);
        else split_text(out, cap, g_drive == 2 ? 0.0 : 1.0);
        break;
    case G_REV:
        if (!v->rev_ok) str_copy(out, cap, lang_tr("N/A"));
        else format_thousands(out, cap, dint(x * (30.0 / GAR_PI)));
        break;
    case G_EBMAP:
    case G_STOPS: snprintf(out, cap, "%d", s->cur); break;
    case G_FINAL: final_text(g, v, out, cap); break;
    default:
        if (idx >= G_STOP1 && idx < G_STOP1 + 3) {
            if (g->s[G_STOPS].cur < idx - G_STOP1 + 1) str_copy(out, cap, lang_tr("N/A"));
            else fuel_text(out, cap, x, g_rel);
        } else {
            ffix(out, cap, x, 2, 0);
        }
        break;
    }
}

static void bput(Buf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void bput(Buf *b, const char *fmt, ...) {
    va_list ap;
    int n;
    if (b->cap - b->n < 512) {
        b->cap = b->cap ? b->cap * 2 : 8192;
        b->p = xrealloc(b->p, b->cap);
    }
    va_start(ap, fmt);
    n = vsnprintf(b->p + b->n, b->cap - b->n, fmt, ap);
    va_end(ap);
    if (n > 0) b->n += (size_t)n < b->cap - b->n ? (size_t)n : b->cap - b->n - 1;
}

static void svm_setting(Buf *b, const Garage *g, const Veh *v, int idx, const char *name) {
    char text[48];
    const GSet *s = &g->s[idx];
    if (!s->present) return;
    gtext(g, v, idx, text, sizeof(text));
    if (idx == G_FCOMP || idx == G_RCOMP) {
        /* The written .svm keeps the game's text of a compound (the dictionary's), whatever ~Rain Tyre Name shows. */
        const char *cname = phys_compound_name(s->cur);
        str_copy(text, sizeof(text), lang_tr(cname && cname[0] ? cname : "Unknown"));
    }
    bput(b, "%s%sSetting=%d//%s\r\n", s->cur == s->factory ? "//" : "", name, s->cur, text);
}

/* Upgrade levels of the player's car, from the physics' merged HDV ("l0,l1,..."), the installed ones otherwise. */
int up_levels(int *levels, int cap) {
    const char *p = phys_setting_levels();
    int n = 0;
    while (p && *p && n < cap) {
        levels[n++] = atoi(p);
        p = strchr(p, ',');
        if (p) p++;
    }
    while (n < g_up_n && n < cap) levels[n++] = 0;
    return n;
}

/* UpgradeSetting=(a,b): the vehicle's upgrade code (spec_physique_inventaire 3.5): each type's level in the upgrade
   file's order, in as many bits as its levels need (upfile_code_bits), from bit 0 of a; a type whose bits would pass
   the 64th ends it. */
static void up_code(const int *levels, int n, unsigned *a, unsigned *b) {
    unsigned long long code = 0;
    int i, bit = 0;
    for (i = 0; i < g_up_n; i++) {
        int nb = upfile_code_bits(g_up_levels[i]);
        if (bit + nb > 64) break;
        code |= (unsigned long long)((i < n ? levels[i] : 0) & ((1 << nb) - 1)) << bit;
        bit += nb;
    }
    *a = (unsigned)(code & 0xffffffffu);
    *b = (unsigned)(code >> 32);
}

char *svm_text(const Garage *g, const Veh *v) {
    static const int general[] = {G_CGRIGHT, G_CGREAR, G_WEDGE, G_FCOMP, G_RCOMP, G_FUEL, G_STOPS, G_STOP1, G_STOP1 + 1, G_STOP1 + 2};
    static const int susp[] = {G_FARB, G_RARB, G_FTOE, G_RTOE, G_LCASTER, G_RCASTER, G_LTRACK, G_RTRACK, 16, 17, 18, 19, 20, 21,
                               22, 23, 24, 25, 26, 27};
    static const int controls[] = {G_STEER, G_BIAS, G_BPRESS, G_HBPRESS};
    static const int wheel_order[WHEEL_K] = {W_CAMBER, W_PRESS, W_PACKER, W_SPRING, W_RUBBER, W_RIDE, W_SBUMP, W_FBUMP, W_SREB, W_FREB, W_DISC, W_PAD};
    static const char *const basic[4] = {"Downforce", "Balance", "Ride", "Gearing"};
    Buf b = {0, 0, 0};
    size_t i;
    int w, k, written = 0;
    char num[48];
    if (g_garage_veh_path[0]) {
        int levels[32], n = up_levels(levels, 32);
        unsigned a, c;
        char rel[320], *p;
        const char *path = g_garage_veh_path;
        size_t rl = strlen(g_garage_root);
        if (rl && strncasecmp(path, g_garage_root, rl) == 0) {
            path += rl;
            while (*path == '/' || *path == '\\') path++;
        }
        str_copy(rel, sizeof(rel), path);
        for (p = rel; *p; p++) *p = *p == '/' ? '\\' : (char)toupper((unsigned char)*p);
        up_code(levels, n, &a, &c);
        bput(&b, "VehicleClassSetting=\"%s\"\r\nUpgradeSetting=(%d,%d)\r\n//VEH=%s\r\n//UpgradeClass=\r\n", g_veh_class, (int)a, (int)c, rel);
        for (k = 0; k < g_up_n; k++) bput(&b, "//%s=%d\r\n", g_up_type[k], k < n ? levels[k] : 0);
        bput(&b, "//Note: settings commented out if using the default\r\n\r\n");
    }
    bput(&b, "[GENERAL]\r\n");
    {
        size_t nl = strlen(g->notes), at = 0;
        do {
            bput(&b, "Notes=\"%.128s\"\r\n", g->notes + at);
            at += 128;
        } while (at < nl);
    }
    bput(&b, "Symmetric=%d\r\n", g->symmetric ? 1 : 0);
    for (i = 0; i < sizeof(general) / sizeof(general[0]); i++) svm_setting(&b, g, v, general[i], k_gen[general[i]].name);
    bput(&b, "\r\n[LEFTFENDER]\r\n");
    svm_setting(&b, g, v, G_LFLARE, "FenderFlare");
    bput(&b, "\r\n[RIGHTFENDER]\r\n");
    svm_setting(&b, g, v, G_RFLARE, "FenderFlare");
    bput(&b, "\r\n[FRONTWING]\r\n");
    svm_setting(&b, g, v, G_FW, "FW");
    bput(&b, "\r\n[REARWING]\r\n");
    svm_setting(&b, g, v, G_RW, "RW");
    bput(&b, "\r\n[BODYAERO]\r\n");
    svm_setting(&b, g, v, G_RADIATOR, "Radiator");
    svm_setting(&b, g, v, G_DUCT, "BrakeDuct");
    bput(&b, "\r\n[SUSPENSION]\r\n");
    for (i = 0; i < sizeof(susp) / sizeof(susp[0]); i++) svm_setting(&b, g, v, susp[i], k_gen[susp[i]].name);
    bput(&b, "\r\n[CONTROLS]\r\n");
    for (i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) svm_setting(&b, g, v, controls[i], k_gen[controls[i]].name);
    bput(&b, "\r\n[ENGINE]\r\n");
    for (i = G_REV; i <= G_EBMAP; i++) svm_setting(&b, g, v, (int)i, k_gen[i].name);
    bput(&b, "\r\n[DRIVELINE]\r\n");
    svm_setting(&b, g, v, G_FINAL, "FinalDrive");
    svm_setting(&b, g, v, G_REVERSE, "Reverse");
    for (k = 0; k < PHYS_GEARS_MAX; k++) {
        /* Gears are never commented; the written steps never go down (spec 6.2). The game writes Gear1Setting to
           Gear7Setting; the engine's gears past the seventh follow as Gear8Setting and up. */
        const GSet *s = &g->s[gear_idx(k + 1)];
        char text[48];
        if (!s->present) continue;
        if (s->cur > written) written = s->cur;
        gtext(g, v, gear_idx(k + 1), text, sizeof(text));
        bput(&b, "Gear%dSetting=%d//%s\r\n", k + 1, written, text);
    }
    for (i = G_PUMP; i <= G_SPLIT; i++) svm_setting(&b, g, v, (int)i, k_gen[i].name);
    for (w = 0; w < 4; w++) {
        bput(&b, "\r\n[%s]\r\n", k_corner_sec[w]);
        for (k = 0; k < WHEEL_K; k++) svm_setting(&b, g, v, WIDX(w, wheel_order[k]), k_wheel_name[wheel_order[k]]);
    }
    bput(&b, "\r\n[BASIC]\r\n");
    for (k = 0; k < 4; k++) {
        ffix(num, sizeof(num), g->basic[k], 6, 0);
        bput(&b, "%s=%s\r\n", basic[k], num);
    }
    bput(&b, "Custom=%d\r\n\r\n", g->custom ? 1 : 0);
    return b.p;
}

/* Index of a "<name>Setting" line of a section, or -1. */
static int svm_index(const char *sec, const char *name) {
    int i, w;
    for (w = 0; w < 4; w++) {
        if (strcasecmp(sec, k_corner_sec[w]) != 0) continue;
        for (i = 0; i < WHEEL_K; i++) {
            if (strcasecmp(name, k_wheel_name[i]) == 0) return WIDX(w, i);
        }
        return -1;
    }
    if (strcasecmp(sec, "SUSPENSION") == 0) {
        if (strcasecmp(name, "LeftFenderFlare") == 0) return G_LFLARE;
        if (strcasecmp(name, "RightFenderFlare") == 0) return G_RFLARE;
    }
    for (i = 0; i < GEN_N; i++) {
        if (strcasecmp(sec, k_gen[i].sec) == 0 && strcasecmp(name, k_gen[i].name) == 0) return i;
    }
    if (strcasecmp(sec, "DRIVELINE") == 0 && strncasecmp(name, "Gear", 4) == 0 && isdigit((unsigned char)name[4])) {
        /* Gear8 and up: the engine's gears past the seventh. */
        char *end;
        long n = strtol(name + 4, &end, 10);
        if (!*end && n >= 8 && n <= PHYS_GEARS_MAX) return gear_idx((int)n);
    }
    return -1;
}

int starts_ci(const char *s, const char *prefix) {
    return strncasecmp(s, prefix, strlen(prefix)) == 0;
}

/* Every line holding "=" (comments removed) names a ...SETTING before its first "=", or starts with NOTES=,
   DOWNFORCE=, BALANCE=, RIDE=, GEARING=, CUSTOM= or SYMMETRIC=; otherwise the whole file is refused (spec 6.3). */
static int svm_legal(const char *text) {
    char line[512];
    const char *p = text;
    static const char *const ok[7] = {"NOTES=", "DOWNFORCE=", "BALANCE=", "RIDE=", "GEARING=", "CUSTOM=", "SYMMETRIC="};
    while (*p) {
        char *eq, *s, *e;
        int k, good = 0;
        p = text_next_line(p, line, sizeof(line));
        cut_comment(line);
        eq = strchr(line, '=');
        if (!eq) continue;
        s = line;
        while (*s == ' ' || *s == '\t') s++;
        for (k = 0; k < 7; k++) {
            if (starts_ci(s, ok[k])) good = 1;
        }
        e = eq;
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
        if (e - s >= 7 && strncasecmp(e - 7, "SETTING", 7) == 0) good = 1;
        if (!good) return 0;
    }
    return 1;
}

/* A .svm read over the object in setting mode (spec 6.3): "...Setting" lines (nearest step, bounded to the car's
   range), Notes, Symmetric and [BASIC]; then every rule, locked and absent settings back to the factory. */
int svm_parse(Garage *g, const Veh *v, const char *text) {
    char line[512], sec[32] = "";
    const char *p = text;
    int notes = 0;
    if (!svm_legal(text)) return 0;
    while (*p) {
        char *eq, *key, *val, *s;
        p = text_next_line(p, line, sizeof(line));
        if (!trim(line)[0]) {
            /* An empty line closes the section, as in the HDV reader; a line holding only a comment does not. */
            sec[0] = 0;
            continue;
        }
        cut_comment(line);
        s = trim(line);
        if (!s[0]) continue;
        if (s[0] == '[') {
            char *close = strchr(s, ']');
            if (close) *close = 0;
            str_copy(sec, sizeof(sec), s + 1);
            continue;
        }
        eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        key = trim(s);
        val = eq + 1;
        if (strcasecmp(sec, "BASIC") == 0) {
            static const char *const names[4] = {"Downforce", "Balance", "Ride", "Gearing"};
            int k;
            for (k = 0; k < 4; k++) {
                if (strcasecmp(key, names[k]) == 0) g->basic[k] = fmin(1.0, fmax(0.0, atof(val)));
            }
            if (strcasecmp(key, "Custom") == 0) g->custom = atoi(val) != 0;
            continue;
        }
        if (strcasecmp(key, "Notes") == 0) {
            char *q = trim(val);
            size_t n = strlen(g->notes);
            if (!notes) g->notes[0] = 0, n = 0;
            notes = 1;
            str_copy(g->notes + n, sizeof(g->notes) - n, q);
            continue;
        }
        if (strcasecmp(key, "Symmetric") == 0) {
            g->symmetric = atoi(val) != 0;
            continue;
        }
        {
            size_t n = strlen(key);
            char name[64];
            int idx;
            if (n <= 7 || strcasecmp(key + n - 7, "Setting") != 0 || n - 7 >= sizeof(name)) continue;
            memcpy(name, key, n - 7);
            name[n - 7] = 0;
            idx = svm_index(sec, name);
            if (idx < 0) continue;
            g->s[idx].cur = clampc(&g->s[idx], dint(atof(val)));
        }
    }
    rules(g, v, -1);
    return 1;
}

/* ---------- monitor object: build, physics, files ---------- */

void join(char *out, size_t cap, const char *a, const char *b) {
    snprintf(out, cap, "%s/%s", a, b);
}

void settings_dir(char *out, size_t cap) {
    join(out, cap, g_userdir, "Settings");
}

/* Relative Fuel Strategy (spec 1.3): the stops' ranges go down to 0, the step index unchanged. */
static void relative_fuel(Garage *g) {
    int k;
    for (k = 0; k < 3; k++) {
        GSet *s = &g->s[G_STOP1 + k];
        s->count += dint(s->min / fmax(s->step, 0.001));
        if (s->count < 1) s->count = 1;
        s->min = 0;
    }
}

/* The vehicle's files read again into an object: every range and step from the factory (spec 6.4 step 2). */
void build(Garage *g, Veh *v) {
    int i;
    veh_read(v);
    trk_sync();
    gar_from_phys(g, v, 1);
    if (settings_value("Relative Fuel Strategy", 0) != 0) relative_fuel(g);
    rules(g, v, -1);
    for (i = 0; i < SET_ALL; i++) g->s[i].factory = g->s[i].cur;
}

void read_units(void) {
    int u = settings_value("Measurement Units", 0) != 0, d = settings_value("Damper Units", 0) != 0;
    int sp = settings_value("Speed Units", 1) != 0, r = settings_value("Relative Fuel Strategy", 0) != 0;
    int h = settings_value("Horizontal Tire Temps", 1) != 0;
    if (u != g_units || d != g_damper || sp != g_speed || r != g_rel || h != g_horiz) g_dirty = 1;
    g_units = u;
    g_damper = d;
    g_speed = sp;
    g_rel = r;
    g_horiz = h;
}

/* Laps per litre: 1 / (PlayerFuelMult x FuelEstimate x FuelConsumption x FuelUse x Fuel Consumption Multiplier), 0
   when the product is 0 (spec_stands 3.1; spec_garage_moniteur 2.3: NSC 83 L at Orchard Lake Oval, 34 laps). */
void read_laps(void) {
    double est = phys_hdv("ENGINE", "FuelEstimate", 0, -1.0f), d;
    if (!(est > 0)) est = phys_engine("FuelEstimate", 0, 1.0f);
    d = g_trk.fuel_mult * est * phys_engine("FuelConsumption", 0, 0) * g_trk.fuel_use * settings_value("Fuel Consumption Multiplier", 1.0f);
    g_lpl = d > 0 ? 1.0 / d : 0;
}

void refresh(void) {
    int i;
    if (!g_dirty) return;
    for (i = 0; i < SET_ALL; i++) {
        if (i >= G_GEAR8 && !g_gar.s[i].present) {
            /* An engine's gear the car does not have: nothing shows it. */
            g_txt[i][0] = 0;
            g_live[i] = 0;
            continue;
        }
        gtext(&g_gar, &g_garage_veh, i, g_txt[i], sizeof(g_txt[i]));
        g_live[i] = (unsigned char)(context_allows(i) && survives(&g_gar, &g_garage_veh, i));
    }
    g_dirty = 0;
}

/* The car is prepared from the garage's setup as the game does: the .svm text read in setting mode over the vehicle's
   files (spec 7.1), the steps given to the physics. */
static void to_physics(const char *text) {
    static Garage t;
    Veh v;
    if (phys_setting_count() <= 0) return;
    veh_read(&v);
    gar_from_phys(&t, &v, 1);
    if (svm_parse(&t, &v, text)) push_phys(&t);
    phys_apply_settings();
}

void changed_now(void) {
    char *text;
    g_dirty = 1;
    text = svm_text(&g_gar, &g_garage_veh);
    to_physics(text);
    free(text);
}

int file_exists(const char *path) {
#ifndef PHYS_HARNESS
    PlatStat st;
    return plat_stat(path, &st) == 0 && !st.is_dir;
#else
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != 0;
#endif
}

/* The folder that holds the port's UserData for the game folder root (plat_own_root: the game folder itself on the
   Vita, run/ on the PC but in an Open-rFactor copy; the harness has no platform layer: the game folder). */
const char *user_root(const char *root) {
#ifndef PHYS_HARNESS
    return plat_own_root(root);
#else
    return root;
#endif
}

/* A whole file: on the Vita through write_file (a .tmp put in place: a setup is never left half written). */
int write_text(const char *path, const char *text) {
#ifndef PHYS_HARNESS
    return write_file(path, text, strlen(text));
#else
    FILE *f = fopen(path, "wb");
    size_t n = strlen(text);
    int ok;
    if (!f) return 0;
    ok = fwrite(text, 1, n, f) == n;
    fclose(f);
    return ok;
#endif
}

void garage_prepare_car(void) {
    char path[PATH_CAP], *text;
    if (!g_ready) return;
    text = svm_text(&g_gar, &g_garage_veh);
    if (g_userdir[0]) {
        /* After a write the setup is no longer modified (spec 6.2), tempGarage.svm included. */
        join(path, sizeof(path), g_userdir, "tempGarage.svm");
        if (write_text(path, text)) g_gar.modified = 0;
    }
    to_physics(text);
    free(text);
}

/* An AI car's setup file, read in setting mode over the factory setup of the vehicle being read, as the player's: the
   steps go to its settings, the physics applies them after. 0 when the file cannot be read or is refused (the vehicle
   keeps the HDV's setup). */
/* The garage objects the two functions below fill, the program's or, on a thread that prepares cars, the thread's own
   (garage_tables_private). */
static Garage g_setup_shared, g_rules_shared;
static PLAT_THREAD_LOCAL Garage *g_setup_t = &g_setup_shared, *g_rules_t = &g_rules_shared;

void garage_tables_private(void) {
    if (g_setup_t != &g_setup_shared) return;
    g_setup_t = xmalloc(sizeof(Garage));
    g_rules_t = xmalloc(sizeof(Garage));
    memset(g_setup_t, 0, sizeof(Garage));
    memset(g_rules_t, 0, sizeof(Garage));
}

int garage_vehicle_setup(const char *path) {
    Garage *t = g_setup_t;
    Veh v;
    uint8_t *data = 0;
    size_t size = 0;
    int ok;
    if (!path || !path[0] || phys_setting_count() <= 0 || !read_file(path, &data, &size) || !data) return 0;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    veh_read(&v);
    trk_sync();
    gar_from_phys(t, &v, 1);
    ok = svm_parse(t, &v, (const char *)data);
    if (ok) push_phys(t);
    free(data);
    return ok;
}

void garage_rules_vehicle(void) {
    Garage *t = g_rules_t;
    Veh v;
    int i;
    veh_read(&v);
    trk_sync();
    gar_from_phys(t, &v, 0);
    for (i = 0; i < SET_ALL; i++) t->s[i].factory = t->s[i].cur;
    rules(t, &v, -1);
    push_phys(t);
}

/* ---------- harness ---------- */

int garage_line(int index, char *label, size_t lcap, char *text, size_t tcap, int *live) {
    if (index < 0 || index >= SET_ALL) return 0;
    ensure();
    if (index >= G_GEAR8) {
        snprintf(label, lcap, "GEAR %d", gear_no(index));
    } else if (index < GEN_N) {
        str_copy(label, lcap, k_gen_label[index]);
    } else {
        int w = (index - GEN_N) / WHEEL_K, k = (index - GEN_N) % WHEEL_K;
        snprintf(label, lcap, "%s %s", k_corner_gizmo[w], k_wheel_label[k]);
    }
    str_copy(text, tcap, g_ready ? g_txt[index] : "");
    if (live) *live = g_ready && g_live[index];
    return 1;
}

int garage_line_set(int index, int *cur, int *count, int *factory, int *present) {
    if (index < 0 || index >= SET_ALL) return 0;
    ensure();
    *cur = g_gar.s[index].cur;
    *count = g_gar.s[index].count;
    *factory = g_gar.s[index].factory;
    *present = g_ready && g_gar.s[index].present;
    return 1;
}

char *garage_svm_text(void) {
    ensure();
    return svm_text(&g_gar, &g_garage_veh);
}

char *garage_setup_text(void) {
    ensure();
    return g_ready ? svm_text(&g_gar, &g_garage_veh) : 0;
}

/* The settings the session lets the player change (the game's mask, set when a session starts): all of them, or with a
   fixed setup or a parc ferme holding, the FreeSettings mask (spec_garage_moniteur 3.8): bit 0x20 lets the brake bias
   change on board, 0x80 the boost (spec_commandes 6.1, 6.2). */
int garage_adjust_mask(void) {
    return g_fixed || g_parc ? g_free_mask : 0x7FFFFFFF;
}
