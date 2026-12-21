/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The animated pit crew (crew.h; docs/PORTING.md "Animated pit crew"). A function of the port: the game has
 * none (spec_stands 8.2: no actor, no animation, no file opened). Everything in crew.c and its crew_*.c reads the
 * port's own crew set and the CrewView race.c gives; nothing of the simulation is read or written there.
 *
 * The set (crew.ini; docs/PORTING.md gives its keys): its roles (a kind: Wheel, Lollipop or Fuel; the meshes drawn; the
 * clips of each step), the clips' reference car (its four hubs) and the side of its garage, and a model (glTF 2.0
 * binary: one skeleton of nodes, skinned meshes, an animation per clip). Every point of the set is in its glTF frame:
 * right-handed, Y up, metres, the stall's mark at the origin, the car's front +Z, its left +X.
 *
 * crew.c: the sets' and the instances' state, the matrices, the stop's journal, an instance's call each frame
 * (crew_set), the men cleared out of the car, the drawing. crew_load.c: the set read (crew.ini, the glTF model, the
 * roles' geometry); crew_colours.c: ~Pit Crew Team Colours; crew_trolley.c: the fuel trolley's place in the crew;
 * crew_steps.c: a man's clips timed on the service; crew_frame.c: an instance's frame and the men on the real car;
 * crew_early_end.c: a stop that ends early. crew_internal.h is what they share.
 */
#include "crew.h"

#include "addon.h"
#include "ai.h"
#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "image.h"
#include "net.h"
#include "plat.h"
#include "png.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "settings.h"
#include "shaders.h"
#include "spin.h"
#include "third_party/cgltf.h"
#include "third_party/monocypher/monocypher.h"
#include "vec3.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

const char *const k_step[S_STEPS] = {"Garage", "Out", "Ready", "Close", "Guide", "Steady", "Work", "Signal", "Done", "Release",
                                     "Await", "Departed", "Go", "Plug", "Fill", "Unplug", "Back", "End", "Cancel",
                                     "Hold", "Screw", "Move", "Work2", "Hold2", "Screw2", "Signal2", "Mount", "After", "Pickup",
                                     "Steady2", "Mount2", "Putaway", "Match", "Mend", "Home", "MendIn", "MendUp",
                                     "DentsGo", "Rest", "Fetch"};
/* The steps that loop (a list: its clips one after the other, again and again); the others play once (a list: in turn). */
const uint8_t k_loop[S_STEPS] = {1, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0,
                                 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
const char *const k_anchor[A_NONE] = {"FL", "FR", "RL", "RR", "Front", "Rear", "Middle", "Left", "Right", "Filler",
                                      "Screen", "Jack"};

/* The sets loaded (crew_load), each shared by the instances of its kind; g_set is the one being worked with: every
   function below that reads the set reads the current one, set (set_use) by the instance it works for. */
Set g_crew_sets[SETS_MAX];
int g_nsets;
Set *g_cur = &g_crew_sets[0];
/* The instances, by slot: slot 0 the local player's car, CREW_SLOT_AI(i) AI car i's. Each is a block of its own, made
   when its slot is fed the first time and never moved until the track's crews go (crew_load.c free_insts), so that a
   pointer to it stays good from one frame to the next (a mate's Inst.owner); only this table of them grows (g_ninst
   its slots, 0 a slot not fed yet). */
Inst **g_inst;
int g_ninst;
int g_test_mirror; /* test word "crewmirror" */
static char g_test_solo[32]; /* test words "crewcam=" and "crewsolo": the role of the man pictured alone */
static int g_test_slot;      /* and his crew's slot ("crewslot=") */
int g_journal_all; /* test word "crewlogall": every crew's detailed journal, not only the player's */
static int g_pose_all; /* test word "crewposeall": and every crew posed, seen or not */
int g_ground_log; /* test word "crewground": each frame, each wheel lying on the ground (journal) */
static int g_lift_log; /* test word "crewlift": the car's hubs' heights through its service (journal) */
/* test word "crewmove": the instances' table moved at each growth, its old block filled and kept until the track's
   crews go (inst_table_grow, inst_moved_free): a pointer kept into it from one frame to the next reads this filling,
   never a block the heap has given again */
static int g_test_move;
#define CREW_MOVE_FILL 0xDD
static void **g_moved_out;
static int g_nmoved_out, g_moved_out_cap;

void crew_test_journal(int all) {
    g_journal_all = all != 0;
    g_pose_all = all == 2;
}

void crew_test_lift(int on) {
    g_lift_log = on != 0;
}

/* Port tool (test word "crewlift"): every LIFT_LOG_S of the service, from a second before it to a second after its
   release, the heights of the car's four hubs over the stall's ground as the car is drawn (CrewView.hubw: the jacks'
   lift as the player sees it). */
#define LIFT_LOG_S 0.1f
static void lift_journal(Inst *in, int slot) {
    const CrewView *v = &in->v;
    if (!g_lift_log || !JOURNAL(slot) || !v->hubw_ok || v->now < v->t0 - 1.0f || v->now > v->release + 1.0f) return;
    if (v->now < in->lift_said + LIFT_LOG_S) return;
    in->lift_said = v->now;
    crew_say("pitcrew: crew %d lift t=%.2f hubs' heights FL %.3f FR %.3f RL %.3f RR %.3f", slot, v->now - v->t0,
             v->hubw[0][13] - v->stall[10], v->hubw[1][13] - v->stall[10], v->hubw[2][13] - v->stall[10],
             v->hubw[3][13] - v->stall[10]);
}

void crew_test_ground(int on) {
    g_ground_log = on != 0;
}

void crew_test_poses(int on) {
    g_pose_dump = on != 0;
}

void set_use(int k) {
    g_cur = &g_crew_sets[k >= 0 && k < g_nsets ? k : 0];
}

void crew_test_mirror(int on) {
    g_test_mirror = on != 0;
}

void crew_test_move(int on) {
    g_test_move = on != 0;
}

/* The instances' table grown to hold slot (LIST_ROOM: its new slots 0); with the test word "crewmove" moved instead
   to a new block of just that many slots, the old block filled with CREW_MOVE_FILL and kept (inst_moved_free). 0:
   the heap has no room. */
static int inst_table_grow(int slot) {
    Inst **moved;
    if (!g_test_move) return LIST_ROOM(g_inst, g_ninst, slot + 1);
    if (!LIST_ROOM(g_moved_out, g_moved_out_cap, g_nmoved_out + 1)) return 0;
    moved = calloc((size_t)slot + 1, sizeof(*moved));
    if (!moved) return 0;
    if (g_ninst) {
        memcpy(moved, g_inst, (size_t)g_ninst * sizeof(*moved));
        memset(g_inst, CREW_MOVE_FILL, (size_t)g_ninst * sizeof(*moved));
    }
    g_moved_out[g_nmoved_out++] = g_inst;
    g_inst = moved;
    g_ninst = slot + 1;
    return 1;
}

void inst_moved_free(void) {
    while (g_nmoved_out > 0) free(g_moved_out[--g_nmoved_out]);
}

/* The instance of a slot, made (zeroed) when the slot is fed the first time (make); 0 none. */
Inst *inst_of(int slot, int make) {
    if (slot < 0 || (slot >= g_ninst && (!make || !inst_table_grow(slot)))) return 0;
    if (!g_inst[slot] && make) g_inst[slot] = calloc(1, sizeof(Inst));
    return g_inst[slot];
}

int crew_test_clock(int slot, float t[5]) {
    const Inst *in = inst_of(slot, 0);
    if (!in) return 0;
    t[4] = in->tc_call;
    t[0] = in->tc_now;
    t[1] = in->tc_t0;
    t[2] = in->tc_rel;
    t[3] = in->tc_gone;
    return in->tc_have;
}

/* The role of a test view's name ("role", or "role/l", "role/r": a close view of his left or right hand, "role/h" of
   his head) into role, and its hand (0 left, 1 right, VIEW_HEAD his head; -1 none); the set's role (-1 none, "stall"). */
#define VIEW_HEAD 2
static int test_role(const char *role_hand, char role[32], int *hand) {
    const char *slash = strchr(role_hand, '/');
    int r;
    *hand = !slash ? -1 : slash[1] == 'h' ? VIEW_HEAD : slash[1] == 'r';
    str_copy(role, 32, role_hand);
    if (slash && slash - role_hand < 32) role[slash - role_hand] = 0;
    for (r = 0; r < g_set.nroles && strcmp(g_set.role[r].name, role) != 0; r++) {
    }
    return r < g_set.nroles ? r : -1;
}

/* The instance of slot whose set has the role of a test view's name (its car's own, else its mate: crew_set), its set
   in use, *r the role (-1 none: the car's own instance). */
static const Inst *test_inst(int slot, const char *role_hand, char role[32], int *hand, int *r) {
    const Inst *in = inst_of(slot, 0);
    *r = -1;
    *hand = -1;
    if (!in || !in->live) return 0;
    set_use(in->set);
    *r = test_role(role_hand, role, hand);
    if (*r < 0 && in->mate && in->mate->live) {
        set_use(in->mate->set);
        *r = test_role(role_hand, role, hand);
        if (*r >= 0) return in->mate;
        set_use(in->set);
    }
    return in;
}

int crew_test_view(int slot, const char *role_hand, const float cam[4], int solo, float eye[3], float target[3]) {
    float side[3], d[3], centre[3], face[3], ground, az = cam[0], dist = cam[1], h = cam[2];
    char role[32];
    int r, hand;
    /* (a hand's: his fist's middle as drawn) */
    const Inst *in = test_inst(slot, role_hand, role, &hand, &r);
    if (!in) return 0;
    if (strcmp(role, "stall") == 0) {
        /* the stall's mark, its front as the man's: the box and the lane round it (from above) */
        const float *S = in->v.stall;
        v3_copy(centre, S + 9);
        face[0] = -S[6], face[1] = 0.0f, face[2] = -S[8];
        ground = S[10];
    } else {
        const Man *m;
        if (r < 0) return 0;
        m = &in->man[r];
        if (!m->on) return 0;
        v3_copy(centre, m->centre);
        v3_copy(face, m->face);
        ground = m->ground[1];
        if (hand == VIEW_HEAD) {
            /* (his head's middle as drawn: its part, crew_bodies.c) */
            if (!m->parts_on) return 0;
            v3_lerp(centre, m->part[0].a, m->part[0].b, 0.5f);
            ground = centre[1] - 0.1f;
        } else if (hand >= 0) {
            float H[16];
            m_mul(H, m->model, m->hold_arm[hand][2]);
            v3_point(centre, H, g_set.fist[hand]);
            ground = centre[1] - 0.1f;
        }
    }
    /* the view's point moved cam[3] metres along his front; the eye az degrees round from his front, dist metres from
       that point, h metres over the ground, on the side of him (his left or his right) farther from the car's middle:
       the car never between; solo: the crew's other men not drawn */
    v3_mad(centre, centre, face, cam[3]);
    side[0] = face[2];
    side[1] = 0.0f;
    side[2] = -face[0];
    if (in->v.box_ok) {
        float to_car[3] = {in->v.car_m[12] - centre[0], 0.0f, in->v.car_m[14] - centre[2]};
        if (v3_dot(to_car, side) * sinf(az * 3.14159265f / 180.0f) > 0.0f) az = -az;
    }
    v3_scale(d, face, cosf(az * 3.14159265f / 180.0f));
    v3_mad(d, d, side, sinf(az * 3.14159265f / 180.0f));
    v3_mad(eye, centre, d, dist);
    eye[1] = ground + h;
    v3_copy(target, centre);
    if (hand < 0) target[1] -= 0.1f;
    str_copy(g_test_solo, sizeof(g_test_solo), solo ? role : "");
    g_test_slot = slot;
    return 1;
}

#define GARAGE_SIDE_M 0.5f /* m: a sheet's view inside its garage this far inside its box's ends (its side walls) */
#define GARAGE_IN_M 1.0f   /* m: and no deeper than its man, or this far past its front */
#define VIEW_SHORT_M 0.45f /* m: its line to him kept clear of his car but for this much at his end */
#define CLEAR_VIEW_M 0.1f /* m: a sheet's view kept this clear of the car's box and of the garage's front */
#define VIEW_STEP_M 0.05f  /* m: a sheet's view tested against the fuel trolley at points this far apart */

/* Whether segment a-b (world) meets a box (lo, hi: grow metres wider each way) of a frame whose axes are ax[0], ax[1]
   and ax[2] (unit, world) and whose place is o: the slabs' test in that frame. */
static int view_hits_box(const float *const ax[3], const float o[3], const float lo[3], const float hi[3], float grow,
                         const float a[3], const float b[3]) {
    float t0 = 0.0f, t1 = 1.0f, p[2][3];
    int k, e;
    for (e = 0; e < 2; e++) {
        float d[3];
        v3_sub(d, e ? b : a, o);
        for (k = 0; k < 3; k++) p[e][k] = v3_dot(d, ax[k]);
    }
    for (k = 0; k < 3; k++) {
        float l = lo[k] - grow, h = hi[k] + grow, dk = p[1][k] - p[0][k], ta, tb;
        if (fabsf(dk) < 1e-6f) {
            if (p[0][k] < l || p[0][k] > h) return 0;
            continue;
        }
        ta = (l - p[0][k]) / dk;
        tb = (h - p[0][k]) / dk;
        t0 = maxf(t0, minf(ta, tb));
        t1 = minf(t1, maxf(ta, tb));
        if (t0 > t1) return 0;
    }
    return 1;
}

/* Whether segment a-b (world) meets the car's model box (CrewView.box_lo, box_hi, CLEAR_VIEW_M wider each way; car_m:
   its axes the columns 0 to 2, its place the column 3). */
static int view_hits_car(const CrewView *v, const float a[3], const float b[3]) {
    const float *const ax[3] = {v->car_m, v->car_m + 4, v->car_m + 8};
    return view_hits_box(ax, v->car_m + 12, v->box_lo, v->box_hi, CLEAR_VIEW_M, a, b);
}

/* Whether segment a-b (world) meets one of the damage crew's pieces drawn this frame (JobStop.piece: carried, laid
   down or fitted; each its object's box about its pivot, spin_piece_shape), grow metres wider each way. Before (the
   coordinator's review of 12 December 2026): a hand's close view from inside the nose its man carried, black. */
static int view_hits_pieces(const Inst *in, const float a[3], const float b[3], float grow) {
    int k;
    for (k = 0; k < in->job.npiece; k++) {
        const CrewPiece *pc = &in->job.piece[k];
        const float *const ax[3] = {pc->rot, pc->rot + 3, pc->rot + 6};
        SpinPieceShape sh;
        if (spin_piece_shape(in->v.body, pc->bit, &sh) && view_hits_box(ax, pc->pos, sh.lo, sh.hi, grow, a, b))
            return 1;
    }
    return 0;
}

/* Whether segment a-b (world) passes within CLEAR_VIEW_M of the fuel trolley drawn this frame (its boxes: the cart, the
   tank, the mast; crew_trolley_gap_point every VIEW_STEP_M along it, in the stall's frame): not when another man is
   pictured alone (the trolley is drawn with the fuel man). */
static int view_hits_trolley(const Inst *in, const float a[3], const float b[3]) {
    const Role *ro = 0;
    float S[16], Si[16], w[3], p[3];
    int k, i, n;
    if (!in->trolley || !in->trolley->shown) return 0;
    for (k = 0; k < g_set.nroles && !ro; k++) ro = g_set.role[k].rig ? &g_set.role[k] : 0;
    if (!ro || (g_test_solo[0] && strcmp(ro->name, g_test_solo) != 0)) return 0;
    stall_model(in, S);
    m_inv(Si, S);
    n = 1 + (int)(v3_dist(a, b) / VIEW_STEP_M);
    for (i = 0; i <= n; i++) {
        v3_lerp(w, a, b, (float)i / (float)n);
        v3_point(p, Si, w);
        if (crew_trolley_gap_point(ro->rig, p) < CLEAR_VIEW_M) return 1;
    }
    return 0;
}

int crew_test_view_clear(int slot, const float eye[3], const float at[3]) {
    const Inst *in = inst_of(slot, 0);
    const CrewView *v;
    float rel[3], across, ahead, front, lim[3], ends[2], e[3], short_of[3];
    if (!in || !in->live) return 1;
    set_use(in->set);
    v = &in->v;
    /* (the car up to VIEW_SHORT_M short of him: a man at work leaning against it, the fuel man at its filler) */
    v3_sub(rel, at, eye);
    v3_scale(rel, rel, maxf(0.0f, 1.0f - VIEW_SHORT_M / maxf(v3_len(rel), 1e-3f)));
    v3_add(short_of, eye, rel);
    if (v->box_ok && view_hits_car(v, eye, short_of)) return 0;
    /* (the trolley and the pieces of its mate's men too: crew_set) */
    if (view_hits_trolley(in, eye, short_of) || (in->mate && view_hits_trolley(in->mate, eye, short_of))) return 0;
    if (view_hits_pieces(in, eye, eye, CLEAR_VIEW_M)) return 0;
    if (in->mate && view_hits_pieces(in->mate, eye, eye, CLEAR_VIEW_M)) return 0;
    /* the eye on the lane's side of its garage's front, or inside his own garage (its own walls, not the track's,
       between it and the next garages and at its back: within his box's ends, no deeper than him or GARAGE_IN_M past
       its front) */
    v3_sub(rel, eye, v->stall + 9);
    across = v3_dot(rel, v->stall) * (v->garage_left ? 1.0f : -1.0f);
    ahead = -v3_dot(rel, v->stall + 6);
    front = front_near(v, ahead);
    if (!(front >= 0.0f && across > front - CLEAR_VIEW_M)) return 1;
    v3_sub(rel, at, v->stall + 9);
    if (across > maxf(v3_dot(rel, v->stall) * (v->garage_left ? 1.0f : -1.0f), front + GARAGE_IN_M)) return 0;
    if (!crew_box_limits(in, lim, ends)) return 0;
    crew_world_to_set(in, eye, e);
    return e[2] < lim[1] - GARAGE_SIDE_M && e[2] > lim[2] + GARAGE_SIDE_M;
}

#define VIEW_BODY_M 0.12f /* m: a hand's close view: its eye this far outside its man's parts, */
#define VIEW_LINE_M 0.02f /* m: its line to his fist this thick clear of them (but that hand's own arm) */
#define VIEW_PIECE_M 0.15f /* m: and clear of the damage crew's pieces but for this much at his fist */

int crew_test_view_body(int slot, const char *role_hand, const float eye[3], const float at[3], int through_pieces) {
    char role[32];
    float short_of[3];
    int r, hand;
    const Inst *in = test_inst(slot, role_hand, role, &hand, &r);
    if (!in) return 1;
    if (r < 0 || hand < 0) return 1;
    if (bodies_line_into(&in->man[r], eye, eye, VIEW_BODY_M, -1) > 0.0f) return 0;
    /* (out of the pieces, its line clear of them but for VIEW_PIECE_M at his fist: a hand on a piece is on it) */
    v3_sub(short_of, at, eye);
    v3_scale(short_of, short_of, maxf(0.0f, 1.0f - VIEW_PIECE_M / maxf(v3_len(short_of), 1e-3f)));
    v3_add(short_of, eye, short_of);
    if (view_hits_pieces(in, eye, eye, VIEW_BODY_M)) return 0;
    if (!through_pieces && view_hits_pieces(in, eye, short_of, VIEW_LINE_M)) return 0;
    /* (a view of his head: its line clear of all his body but the head it ends in) */
    if (hand == VIEW_HEAD) return bodies_line_into(&in->man[r], eye, short_of, VIEW_LINE_M, -1) <= 0.0f;
    return bodies_line_into(&in->man[r], eye, at, VIEW_LINE_M, hand) <= 0.0f;
}

static int inst_idle(const Inst *in) {
    return !in || !in->live || in->men_out == 0;
}

int crew_idle(int slot) {
    const Inst *in = inst_of(slot, 0);
    return inst_idle(in) && (!in || inst_idle(in->mate));
}
/* scratch of the poses (the largest skeleton: NODES_MAX): t r s a node, the last step's, the world of each node */
float g_local[NODES_MAX * 10], g_prev[NODES_MAX * 10], g_world[NODES_MAX * 16];
static float g_tmp_pose[NODES_MAX * 10]; /* a step's pose at another step's start */
/* "prof pitcrew:" counts (crew_prof_tail). */
static unsigned g_p_inst, g_p_men, g_p_tris, g_p_draws, g_p_posed;
static uint64_t g_p_pose_us, g_p_draw_us;

int g_quiet; /* a snapshot of an instance's wheels (trips_plan): its journal held */
int g_snap;  /* the same: how far each wheel in a man's hands has moved since his span took it (Inst.omove) */
void crew_say(const char *fmt, ...) {
    va_list ap;
    if (g_quiet) return;
    va_start(ap, fmt);
    log_vline(glview_log, 400, fmt, ap);
    va_end(ap);
}

/* ---- matrices (column-major, as gfx.h) ---- */

void m_trs(float m[16], const float t[3], const float q[4], const float s[3]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = (1 - 2 * (y * y + z * z)) * s[0];
    m[1] = (2 * (x * y + z * w)) * s[0];
    m[2] = (2 * (x * z - y * w)) * s[0];
    m[3] = 0;
    m[4] = (2 * (x * y - z * w)) * s[1];
    m[5] = (1 - 2 * (x * x + z * z)) * s[1];
    m[6] = (2 * (y * z + x * w)) * s[1];
    m[7] = 0;
    m[8] = (2 * (x * z + y * w)) * s[2];
    m[9] = (2 * (y * z - x * w)) * s[2];
    m[10] = (1 - 2 * (x * x + y * y)) * s[2];
    m[11] = 0;
    m[12] = t[0];
    m[13] = t[1];
    m[14] = t[2];
    m[15] = 1;
}

/* out = a x b, affine (the last rows 0 0 0 1). */
void m_mul(float out[16], const float a[16], const float b[16]) {
    float r[16];
    int c, k;
    for (c = 0; c < 4; c++) {
        for (k = 0; k < 3; k++) r[c * 4 + k] = a[k] * b[c * 4] + a[4 + k] * b[c * 4 + 1] + a[8 + k] * b[c * 4 + 2] + (c == 3 ? a[12 + k] : 0.0f);
        r[c * 4 + 3] = c == 3 ? 1.0f : 0.0f;
    }
    memcpy(out, r, sizeof(r));
}

void m_point(const float m[16], const float p[3], float out[3]) {
    int k;
    float r[3];
    for (k = 0; k < 3; k++) r[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
    memcpy(out, r, sizeof(r));
}

/* out = m^-1, affine (a mirror allowed). */
void m_inv(float out[16], const float m[16]) {
    float a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], i = m[10], det, r[16];
    int k;
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (fabsf(det) < 1e-12f) det = 1e-12f;
    det = 1.0f / det;
    r[0] = (e * i - f * h) * det;
    r[4] = (c * h - b * i) * det;
    r[8] = (b * f - c * e) * det;
    r[1] = (f * g - d * i) * det;
    r[5] = (a * i - c * g) * det;
    r[9] = (c * d - a * f) * det;
    r[2] = (d * h - e * g) * det;
    r[6] = (b * g - a * h) * det;
    r[10] = (a * e - b * d) * det;
    r[3] = r[7] = r[11] = 0;
    for (k = 0; k < 3; k++) r[12 + k] = -(r[k] * m[12] + r[4 + k] * m[13] + r[8 + k] * m[14]);
    r[15] = 1;
    memcpy(out, r, sizeof(r));
}


static void man_clear(Inst *in, Man *m, int slot, int r);

/* Port tool (journal): a man's gestures in his repair (Mend, in his order: crew_steps.c mend_next), each clip and the
   clock it starts at: "pitcrew: crew <slot> gestures <role>: <clip> <from> ..." (the drill's pictures every 0.1 s). */
static void journal_gestures(int slot, const Role *ro, const Seg *sg) {
    char line[400];
    float t = sg->a, end = sg->b < 1e6f ? sg->b : sg->a;
    int i, c = 0, n = ro->nclip[S_MEND];
    if (sg->step != S_MEND || !sg->order || n <= 0 || !(sg->rate > 0.0f)) return;
    snprintf(line, sizeof(line), "pitcrew: crew %d gestures %s:", slot, ro->name);
    for (i = 0; i < MEND_GESTURES_MAX && t < end - 1e-3f && strlen(line) < sizeof(line) - 80; i++) {
        const Clip *cl;
        size_t len = strlen(line);
        c = mend_next(sg->order, i, c, n);
        cl = &g_set.clips[ro->clip[S_MEND][c]];
        snprintf(line + len, sizeof(line) - len, " %s %.2f", cl->name, t);
        if (!(cl->dur > 0)) break;
        t += cl->dur / sg->rate;
    }
    crew_say("%s", line);
}

/* Port tool (journal): each man's whole plan of the stop, every step with its clock (the session's) and its rate,
   twelve to a line: "pitcrew: crew <slot> plan <role>: <step> <from> <to> x<rate> ..." (-1: not timed yet, a walk
   home that waits for the car to leave; the men's spacing measured off the game: tools/pitcrew's checks); then his
   repair's gestures (journal_gestures). */
static void journal_plan(const Inst *in, int slot, int mode) {
    Seg seg[SEGS];
    int r, s, n;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        char line[400];
        if (!ro->nchunk || (in->stopgo ? !ro->stopgo : (mode < 2 && !ro->lite))) continue;
        n = segments(in, ro, r, seg);
        for (s = 0; s < n; s++) {
            size_t len;
            if (s % 12 == 0) snprintf(line, sizeof(line), "pitcrew: crew %d plan %s:", slot, ro->name);
            len = strlen(line);
            snprintf(line + len, sizeof(line) - len, " %s %.2f %.2f x%.2f", k_step[seg[s].step],
                     seg[s].a < 1e6f ? seg[s].a : -1.0f, seg[s].b < 1e6f ? seg[s].b : -1.0f, seg[s].rate);
            if (s % 12 == 11 || s == n - 1) crew_say("%s", line);
        }
        for (s = 0; s < n; s++) journal_gestures(slot, ro, &seg[s]);
    }
}

/* Port tool: the stop's moments as the crew takes them (the player's crew once drawn; an AI car's whether posed or not). */
static void journal_stop(Inst *in, int slot, int mode) {
    const CrewView *v = &in->v;
    if (in->logged < 1) {
        /* (a mate: the set it lends its men to, its car's own instance's) */
        const Set *lent_to = crew_lent_to(in);
        const char *lends = !in->owner ? "" : lent_to ? lent_to->name : "(a set out of the table)";
        in->logged = 1;
        crew_say("pitcrew: crew %d called at t=%.2f (state %d), %s, garage on the car's %s, %s, set %s%s%s (the car %s)%s",
            slot, in->t_call, v->state,
            in->stopgo ? "stop/go: its stop/go roles" : mode < 2 ? "its light roles" : "every role",
            v->garage_left ? "left" : "right", in->mirror ? "the set mirrored" : "the set as made", g_set.name,
            in->owner ? ": the men it lends to " : "", lends,
            v->kind == CAR_OPEN ? "an open-wheeler" : v->kind == CAR_CLOSED ? "a closed car" : v->kind == CAR_STOCK ? "a stock car" : "of unknown kind",
            slot ? " (AI car's crew)" : "");
        /* a set of Mods/PitCrew that asks for its own stops (crew_mods.c crew_min_stop_set, crew_steps.c
           crew_min_stop) */
        if (!in->owner && g_set.mod && g_set.stop_gestures)
            crew_say("pitcrew: crew %d: set %s: StopLength=Gestures read: %s", slot, g_set.name,
                     slot >= 1 && ai_remote(slot - 1)
                         ? "a remote car: the stop its machine made, its men's gestures fitted into it"
                     : net_active() ? "online: the stop as long as its men's gestures and its lent men's, never shorter "
                                      "than the pack's set's"
                                    : "the stop as long as its men's gestures and its lent men's");
    }
    if (in->logged < 2 && v->started) {
        in->logged = 2;
        crew_say("pitcrew: crew %d service t0=%.2f release=%.2f (%.2f s), jacks FL %.2f-%.2f FR %.2f-%.2f RL %.2f-%.2f RR %.2f-%.2f, fuel %.2f-%.2f, "
            "stop/go %d, car's R %.2f m from the stall's mark, gestures %s%.2fx%s",
            slot, v->t0, v->release, v->release - v->t0, v->up[0], v->down[0], v->up[1], v->down[1], v->up[2], v->down[2], v->up[3], v->down[3],
            v->fuel0, v->fuel1, v->stopgo,
            sqrtf((v->car[9] - v->stall[9]) * (v->car[9] - v->stall[9]) + (v->car[11] - v->stall[11]) * (v->car[11] - v->stall[11])),
            in->paced ? "at the set's pace " : "squeezed into the game's windows (", in->paced ? in->pace : 1.0f,
            in->paced ? ", the stop waiting for them" : " at least)");
        crew_say("pitcrew: crew %d damage at the service's start: repair %d (%.1f s), pieces off 0x%x, hanging 0x%x, "
                 "%d pieces the crew knows, ends %d, dents at the ends %d, mended without a piece %d", slot,
                 in->job.level, (double)in->job.repair_t, in->job.gone, in->job.semi, v->npiece, in->job.ends,
                 in->job.dent_ends, in->job.dents);
        crew_repair_said(in, slot);
        if (in->job.ends && (jobs_rounds(in, 0) || jobs_rounds(in, 1)))
            crew_say("pitcrew: crew %d damage crews: the front's %d piece(s) in %d round(s), the rear's %d in %d (one "
                     "piece a round within the repair's time, the two ends together)", slot,
                     in->job.ends & 1 ? in->job.rounds[0] : 0, in->job.ends & 1 ? jobs_rounds(in, 0) : 0,
                     in->job.ends & 2 ? in->job.rounds[1] : 0, in->job.ends & 2 ? jobs_rounds(in, 1) : 0);
        {
            /* each man's work on the car this stop: its steps' speeds and spans (port tool: the animation never cut, the
               work inside its wheel's lifted window) */
            int r, s, n, mode2 = mode;
            Seg seg[SEGS];
            for (r = 0; r < g_set.nroles; r++) {
                const Role *ro = &g_set.role[r];
                char line[400];
                size_t len;
                int bad = 0;
                if (!man_in_stop(in, r, mode2)) continue;
                n = segments(in, ro, r, seg);
                snprintf(line, sizeof(line), "pitcrew: crew %d %s:", slot, ro->name);
                for (s = 0; s < n; s++) {
                    int st = seg[s].step, w = -1;
                    if (st != S_CLOSE && st != S_WORK && st != S_WORK2 && st != S_MOUNT && st != S_MOUNT2 && st != S_SCREW && st != S_SCREW2 &&
                        st != S_GO && st != S_PLUG && st != S_UNPLUG && st != S_GUIDE && st != S_RELEASE && st != S_MATCH)
                        continue;
                    len = strlen(line);
                    snprintf(line + len, sizeof(line) - len, " %s %.2f-%.2f x%.2f", k_step[st], seg[s].a - v->t0, seg[s].b - v->t0, seg[s].rate);
                    /* a wheel's work past its jacks' drop */
                    if (st == S_WORK || st == S_SCREW || st == S_MOUNT) w = ro->wheel;
                    if (st == S_WORK2 || st == S_SCREW2 || st == S_MOUNT2) w = ro->wheel2;
                    if (w >= 0) {
                        int aw = in->mirror ? (w ^ 1) : w;
                        if (v->down[aw] > v->up[aw] && seg[s].b > v->down[aw] + 1e-3f) bad = 1;
                    }
                    /* the nozzle out, the wave given, before the car goes */
                    if (st == S_UNPLUG && ro->unplug_at >= 0 && seg[s].off <= 0.0f &&
                        seg[s].a + unplug_at_s(&g_set, ro) / seg[s].rate > v->release + 1e-3f)
                        bad = 1;
                    if (st == S_RELEASE && seg[s].a + release_at_s(&g_set, ro) / seg[s].rate > v->release + 1e-3f) bad = 1;
                }
                len = strlen(line);
                snprintf(line + len, sizeof(line) - len, "%s", bad ? " (A GESTURE PAST ITS WINDOW)" : "");
                crew_say("%s", line);
            }
        }
        journal_plan(in, slot, mode);
    }
    if (in->logged == 2 && in->t_left > 0) {
        /* again once the car has left: the walks home that wait for it timed now */
        in->logged = 3;
        journal_plan(in, slot, mode);
    }
}

/* A view's call is a new one for a live instance (race_start.c crew_show, ai_pits.c crew_track: called again while its
   men are out), or a service that starts after its stop ended early (the player's car handed to the AI during its
   service, then served by it at the stall: its men come out again). */
static int new_call(const Inst *in, const CrewView *v) {
    return (v->call >= 0 && in->v.call >= 0 && v->call != in->v.call) || (in->t_cut > 0 && v->started && v->t0 > in->t_cut);
}

/* Port tool (journal, "A stop that ends early"): where each man shown was when the stop ended, and how he goes back. */
static void journal_cut(Inst *in, int slot, int mode, const char *why) {
    char line[600];
    size_t len;
    int r, n, k, cur, men = 0;
    Seg seg[SEGS];
    snprintf(line, sizeof(line), "pitcrew: crew %d: %s at t=%.2f: the men go back:", slot, why, in->t_cut);
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        if (!man_in_stop(in, r, mode)) continue;
        n = segments(in, ro, r, seg);
        cur = -1;
        for (k = 0; k < n; k++) {
            if (seg[k].a < in->t_cut) cur = k;
        }
        len = strlen(line);
        if (cur < 0 || (seg[cur].step == S_END && cur > 0)) {
            snprintf(line + len, sizeof(line) - len, " %s already back,", ro->name);
            continue;
        }
        men++;
        /* his step at the cut, then the way he goes (the step after it that plays his walk) */
        k = cur + 1;
        while (k < n && seg[k].step != S_BACK && seg[k].step != S_CANCEL && seg[k].step != S_END) k++;
        snprintf(line + len, sizeof(line) - len, " %s %s then %s,", ro->name, k_step[seg[cur].step],
                 k < n && seg[k].step == S_END && seg[cur].step == S_GARAGE ? "stays in the garage" : k < n ? k_step[seg[k].step] : "?");
        if (in->cut_wait[r] > 0) {
            len = strlen(line) - 1;
            snprintf(line + len, sizeof(line) - len, " after %.1f s,", in->cut_wait[r]);
        }
    }
    len = strlen(line);
    if (len && line[len - 1] == ',') line[len - 1] = 0;
    if (!men) str_copy(line + strlen(line), sizeof(line) - strlen(line), " none out");
    glview_log(line);
}

/* A bone's palette rows (12 floats: the 3 x 4 rows the skinning reads) from its column-major matrix. */
void pal_rows(float *o, const float M[16]) {
    int k;
    for (k = 0; k < 3; k++) {
        o[k * 4] = M[k];
        o[k * 4 + 1] = M[4 + k];
        o[k * 4 + 2] = M[8 + k];
        o[k * 4 + 3] = M[12 + k];
    }
}

/* A stop cut short: the view its men walk back on (vv, filled then), else v itself. */
static const CrewView *stop_cut(Inst *in, int slot, int mode, const CrewView *v, CrewView *vv) {
    /* A stop that ends early (the user: the player's car put in its garage by Escape during its
       service, the men stayed at their posts until the stop's state 0 and vanished then): from then on each man
       still out goes back to the garage on foot (seg_cut), moved out of the car's box (man_clear) as after a
       departure:
       - before its service, the stop's state 4 (the car placed in its garage, Escape on the approach; the request
         given up, the stall missed; an AI car put away before its service);
       - during its service, the stop's state no longer 3 before its release (the car placed in its garage or on the
         grid, Escape; an AI car's stop ended before its time): the service is over, the car gone from its stall;
       - the view's ended (race.c): the game's crew hidden (the stop's state 0), or a new session.
       The game's still crew keeps its own rule (manual "The crew once the player's car is placed again in its
       garage (the game's rule)"): only the port's animated men walk back. Once cut, the men walk back on the stop's
       own view (its stall, its service as it went, the car as it was served and as the crew saw it there: its
       wheels, its filler), this frame's clock, drawing and car's place (where the men must not stand: man_clear)
       taken. A new session's clock starting again from 0 (CREW_ENDED_SESSION): the walk goes on on the instance's
       own clock (clock_off). */
    float now = v->now + in->clock_off;
    char what[240];
    const char *why = 0;
    if ((v->ended || in->t_cut > 0) && now < in->v.now - 1.0f) {
        in->clock_off = in->v.now - v->now;
        crew_say("pitcrew: crew %d: the session's clock went back from %.2f to %.2f (a new session): the men's walk back goes on on its own clock", slot,
            in->v.now, v->now);
        now = in->v.now;
    }
    if (in->t_cut > 0) {
        /* cut already */
    } else if (v->ended) {
        why = v->ended == CREW_ENDED_SESSION ? "a new session (every car placed in its garage)" : "the stop over (the game's crew hidden: the stop's state 0)";
    } else if (!v->started && v->state == 4) {
        snprintf(what, sizeof(what), "the stop called off before its service (the stop's state 4, the car's R %.1f m from the stall's mark, %.1f m from its garage spot%s)",
                 v->away, v->garage_dist, v->garage_dist >= 0 && v->garage_dist < GARAGED_M ? ": in its garage" : "");
        why = what;
    } else if (in->v.started && in->release > in->t0 && now < in->release && v->state != 3) {
        snprintf(what, sizeof(what), "%s %.2f s before its release (the stop's state %d, the car's R %.1f m from the stall's mark, %.1f m from its garage spot%s)",
                 v->state == 2 ? "the service handed to the AI" : "the car taken off its stall", in->release - now, v->state, v->away, v->garage_dist,
                 v->garage_dist >= 0 && v->garage_dist < GARAGED_M ? ": in its garage" : "");
        why = what;
    }
    if (why) {
        /* the wheels then and each man's walks home with them (trips_plan sets t_cut) */
        set_use(in->set);
        trips_plan(in, slot, mode, now);
        journal_cut(in, slot, mode, why);
    }
    if (in->t_cut > 0) {
        *vv = in->v;
        vv->now = now;
        vv->drawn = v->drawn;
        vv->near = v->near;
        vv->state = v->state;
        vv->ended = v->ended;
        vv->away = v->away;
        vv->garage_dist = v->garage_dist;
        vv->box_ok = v->box_ok;
        memcpy(vv->car_m, v->car_m, sizeof(vv->car_m));
        memcpy(vv->box_lo, v->box_lo, sizeof(vv->box_lo));
        memcpy(vv->box_hi, v->box_hi, sizeof(vv->box_hi));
        memcpy(vv->livery, v->livery, sizeof(vv->livery));
        v = vv;
    }
    return v;
}

/* The crew no longer shown: its men off, and its departure said once. */
static void crew_gone(Inst *in, int slot, const CrewView *v) {
    int k;
    for (k = 0; k < ROLES_MAX; k++) in->man[k].on = 0;
    if (in->live) {
        /* (on the stop's own clock: a walk back across a new session counts on from the old one) */
        float at = v ? v->now + in->clock_off : 0.0f;
        crew_say("pitcrew: crew %d gone at t=%.2f", slot, at);
        for (k = 0; k < g_set.nroles; k++) {
            /* port tool: the props go with the men (journal) */
            if (!g_set.role[k].props[0] || !in->man[k].props_said) continue;
            in->man[k].props_said = 0;
            crew_say("pitcrew: crew %d %s: its props (%s) gone with the men at t=%.2f", slot, g_set.role[k].name, g_set.role[k].props, at);
            trolley_report(in, &g_set.role[k], slot);
        }
        in->tc_gone = at;
        in->tc_have |= 8;
    }
    in->live = 0;
    in->logged = 0;
    in->men_out = -1;
}

/* The crew called: its steps' start, its set, its garage's side. */
static void crew_call(Inst *in, int slot, const CrewView *v) {
    /* the crew called (or the clock went back: a session again; or called again while its men are out: a new stop,
       race_start.c crew_show): its steps start now, or at the call the simulation took (crew_min_stop's); the set
       of its car's kind (~Pit Crew Car Kind; unknown: the first set) */
    int again = in->live && in->t_cut > 0 && v->started && v->t0 > in->t_cut, own = set_for(v->kind);
    in->live = 1;
    in->logged = 0;
    /* a mate: the pack's set that completes its car's set of Mods/PitCrew, its lent men alone (crew_mods.c) */
    in->set = in->owner ? crew_mods_mate(own) : own;
    if (in->set < 0) in->set = own;
    in->roles_on = in->owner ? crew_lent_roles(in->set, g_crew_sets[own].complete) : ~0u;
    set_use(in->set);
    /* (a service after its stop ended early: its men out from now on) */
    in->t_call = v->call >= 0 && v->call <= v->now && !again ? v->call : v->now;
    /* the gestures at the set's pace when the stop waits for them: the set the stop's length was made from
       (crew_min_stop: the pack's, or a mod's with StopLength=Gestures) and the pack's men lent to it; a set of
       Mods/PitCrew's men without it fitted into that stop's windows. A remote car's stop is its own machine's (net_cars.c
       NET_EV_STOP), made from that machine's set: a set of Mods/PitCrew's men fitted into its windows there, at their
       own speed when the windows are theirs (the same set), quicker in shorter ones (ai.h ai_remote) */
    {
        int ms = crew_min_stop_set(v->kind);
        unsigned lent;
        in->paced = port_on(PORT_PIT_CREW_MIN_STOP) &&
                    (in->set == ms || (in->owner && ms >= 0 && in->set == crew_stop_mate(ms, &lent))) &&
                    !(slot >= 1 && ai_remote(slot - 1) && !in->owner && g_crew_sets[in->set].mod);
    }
    in->pace = set_pace(&g_set, v->kind);
    in->men_out = -1;
    in->t_app = in->t_cut = in->t_left = in->clock_off = in->t_lower = 0;
    in->kept = 0;
    memset(in->yield, 0, sizeof(in->yield));
    memset(in->yield_to, 0, sizeof(in->yield_to));
    memset(in->yield_most, 0, sizeof(in->yield_most));
    memset(in->ntrip, 0, sizeof(in->ntrip));
    memset(in->cut_wait, 0, sizeof(in->cut_wait));
    {
        int q;
        for (q = 0; q < OBJS; q++) {
            in->omode[q] = 0;
            in->otrip[q] = -1;
            in->olatch_ok[q] = 0;
        }
    }
    in->filler_said = 0;
    in->hubs_said = 0;
    in->lift_said = -INF;
    in->held_said = 0;
    memset(in->tool_said, 0, sizeof(in->tool_said));
    in->back_said = 0;
    {
        int q;
        for (q = 0; q < ROLES_MAX; q++) {
            in->man[q].push_side = -1;
            in->man[q].push = 0;
            in->man[q].push_w[0] = in->man[q].push_w[1] = 0;
        }
    }
    in->pre_man = in->pre_car = 0;
    in->pre_who = in->pre_said = 0;
    memset(&in->job, 0, sizeof(in->job));
    memset(&in->chk, 0, sizeof(in->chk));
    if (in->trolley) {
        crew_trolley_hide(in->trolley);
        crew_trolley_measures_reset(in->trolley);
    }
    in->turn_ok = 0;
    memset(in->turn, 0, sizeof(in->turn));
    in->rh_ok = in->rfill_ok = 0;
    {
        int q;
        for (q = 0; q < ROLES_MAX; q++) in->tool_best[q][0] = in->tool_best[q][1] = 1e9f;
    }
    memset(in->ostate, 0, sizeof(in->ostate));
    memset(in->osaid, 0, sizeof(in->osaid));
    memset(in->ohold, 0xff, sizeof(in->ohold));
    memset(in->oground_ok, 0, sizeof(in->oground_ok));
    in->stopgo = v->stopgo;
    in->tc_have &= 1;
    in->tc_call = in->t_call;
    in->tc_have |= 16;
    /* the garage on the clips' side, or mirrored */
    in->mirror = (v->garage_left ? g_set.garage_right : !g_set.garage_right) ^ g_test_mirror;
}

/* The service started: its release and the men's steps as the simulation gives them. */
static void crew_started(Inst *in, const CrewView *v) {
    int w;
    if (!in->kept) {
        in->kept = 1;
        for (w = 0; w < 4; w++) in->up[w] = in->down[w] = 0;
        in->fuel0 = 0;
        in->fuel1 = -1.0f;
    }
    for (w = 0; w < 4; w++) {
        if (v->down[w] > v->up[w]) {
            in->up[w] = v->up[w];
            in->down[w] = v->down[w];
        }
        in->v.up[w] = in->up[w];
        in->v.down[w] = in->down[w];
    }
    if (v->fuel1 > v->fuel0 + 0.05f) {
        in->fuel0 = v->fuel0;
        in->fuel1 = v->fuel1;
    }
    in->v.fuel0 = in->fuel0;
    in->v.fuel1 = in->fuel1;
    if (v->release > v->t0) {
        in->t0 = v->t0;
        in->release = v->release;
    }
    if (in->release > in->t0) {
        in->v.t0 = in->t0;
        in->v.release = in->release;
        in->tc_t0 = in->t0;
        in->tc_rel = in->release;
        in->tc_have |= 2 | 4;
    }
}

/* Each man's steps of this stop, and how many men are still out. */
static void crew_segments(Inst *in, const CrewView *v, int mode, Seg segs[ROLES_MAX][SEGS], int nseg[ROLES_MAX]) {
    /* its men still out (crew_idle): each role shown whose steps have not reached his End after his walk back */
    int k, out = 0;
    for (k = 0; k < ROLES_MAX; k++) nseg[k] = 0;
    for (k = 0; k < g_set.nroles; k++) {
        const Role *ro = &g_set.role[k];
        int n, s, cur = -1;
        if (!man_in_stop(in, k, mode)) continue;
        n = nseg[k] = segments(in, ro, k, segs[k]);
        for (s = 0; s < n; s++) {
            if (v->now >= segs[k][s].a && v->now < segs[k][s].b) cur = s;
        }
        if (cur < 0) cur = n - 1;
        /* (an End between two walks home is not his last: Inst.trip) */
        if (cur >= 0 && !(segs[k][cur].step == S_END && cur > 0 && segs[k][cur].b >= INF)) out++;
    }
    in->men_out = out;
}

/* Port tool (journal, once a stop at its start): each man at the service's start, at his place since when (his Out
   over) or still on his way there. */
static void places_journal(const Inst *in, int slot, Seg segs[][SEGS], const int *nseg) {
    int r, k;
    for (r = 0; r < g_set.nroles; r++) {
        float out0 = -1.0f, out_end = -1.0f;
        int at = -1;
        for (k = 0; k < nseg[r]; k++) {
            if (segs[r][k].step == S_OUT) out0 = segs[r][k].a, out_end = segs[r][k].b;
            if (segs[r][k].a <= in->v.t0) at = k;
        }
        if (crew_out_turn(in, &g_set.role[r])) {
            /* (a wheel man out at his turn: in the garage as the car came) */
            if (out_end < 0.0f)
                crew_say("pitcrew: crew %d places: %s stays in the garage (no tyre of his side)", slot,
                         g_set.role[r].name);
            else
                crew_say("pitcrew: crew %d places: %s in the garage at the stop, out at his turn %.1f s after it, at "
                         "his place %.1f s after it", slot, g_set.role[r].name, out0 - in->v.t0, out_end - in->v.t0);
            continue;
        }
        if (at < 0 || out_end < 0.0f) continue;
        if (out_end > in->v.t0)
            crew_say("pitcrew: crew %d places: %s STILL ON HIS WAY OUT at the stop (%.1f s more)", slot,
                     g_set.role[r].name, out_end - in->v.t0);
        else
            crew_say("pitcrew: crew %d places: %s in place %.1f s before the stop (%s then)", slot, g_set.role[r].name,
                     in->v.t0 - out_end, k_step[segs[r][at].step]);
    }
}

/* The palettes of a man's chunks, from his skeleton's pose. */
static void man_palettes(Man *m, const Role *ro) {
    int c;
    int need = 0;
    for (c = 0; c < ro->nchunk; c++) need += g_set.chunks[ro->chunk0 + c].nb * 12;
    if (need > m->pal_cap) {
        m->pal = xrealloc(m->pal, (size_t)need * sizeof(float));
        m->pal_cap = need;
    }
    need = 0;
    for (c = 0; c < ro->nchunk; c++) {
        const Chunk *ch = &g_set.chunks[ro->chunk0 + c];
        int b;
        /* (the fuel trolley's chunks: trolley_frame) */
        for (b = 0; b < ch->nb && !ch->rig; b++) {
            float M[16];
            m_mul(M, g_world + ch->node[b] * 16, ch->ibm[b]);
            pal_rows(m->pal + need + b * 12, M);
        }
        need += ch->nb * 12;
    }
}

/* A man's centre and his foot on the ground, from his hips. */
static void man_centre(Man *m, const Role *ro) {
    float hips[3] = {0, 0, 0};
    if (ro->hips >= 0) {
        hips[0] = g_world[ro->hips * 16 + 12];
        hips[1] = g_world[ro->hips * 16 + 13];
        hips[2] = g_world[ro->hips * 16 + 14];
    }
    m_point(m->model, hips, m->centre);
    hips[1] = 0.02f;
    m_point(m->model, hips, m->ground);
    if (ro->hips >= 0) {
        /* (the hips' bone's z: his front in the set's skeletons, glTF's) */
        v3_turn(m->face, m->model, g_world + ro->hips * 16 + 8);
        m->face[1] = 0.0f;
        v3_unit(m->face, 1e-6f);
    }
}

/* The last step's pose at time t, as a man's is blended from it into step cur's: an idle (a loop) goes on, a gesture
   stays where it ended. */
static void prev_pose(const Role *ro, const Seg *seg, int cur, float t, float *out) {
    Seg p = seg[cur - 1];
    if (!k_loop[p.step]) t = seg[cur].a;
    else p.b = INF;
    pose_at(ro, &p, t, out);
}

/* How long a man's pose is blended from his last step's into step cur's: BLEND, longer when a joint has far to go
   (BLEND_DEG_S at most, BLEND_MAX), as a man takes his time from one thing to the next (the author found the men
   robotic, 11 December 2026: a snap between two gestures). */
static float blend_length(const Role *ro, const Seg *seg, int cur) {
    /* his body's joints only (his props' nodes, a hose or a wheel, swing as they may) */
    const int body[] = {g_set.spine, g_set.arm[0][0], g_set.arm[0][1], g_set.arm[0][2], g_set.arm[1][0],
                        g_set.arm[1][1], g_set.arm[1][2], g_set.leg[0][0], g_set.leg[0][1], g_set.leg[1][0],
                        g_set.leg[1][1]};
    float most = 0.0f;
    int i;
    pose_at(ro, &seg[cur - 1], seg[cur].a, g_prev);
    pose_at(ro, &seg[cur], seg[cur].a, g_tmp_pose);
    for (i = 0; i < (int)(sizeof(body) / sizeof(body[0])); i++) {
        const float *a = g_prev + body[i] * 10 + 3, *b = g_tmp_pose + body[i] * 10 + 3;
        float d;
        if (body[i] < 0) continue;
        d = fabsf(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
        most = maxf(most, 2.0f * acosf(minf(d, 1.0f)) * 57.29578f);
    }
    return minf(maxf(most / BLEND_DEG_S, BLEND), BLEND_MAX);
}

/* Man r of the crew at this frame: his step, his pose, his place, his palettes and his props. */
static void man_pose(Inst *in, const CrewView *v, int slot, int mode, int r, Seg *seg, int n_seg, float hub[4][3]) {
    const Role *ro = &g_set.role[r];
    Man *m = &in->man[r];
    int n, s, cur = -1, i;
    float w = 1.0f, idle;
    CrewLife life;
    m->on = m->parts_on = 0;
    if (!ro->nchunk) return;
    if (in->stopgo ? !ro->stopgo : (mode < 2 && !ro->lite)) return;
    n = n_seg;
    for (s = 0; s < n; s++) {
        if (v->now >= seg[s].a && v->now < seg[s].b) cur = s;
    }
    if (cur < 0) cur = n - 1;
    if (cur < 0) return;
    if (seg[cur].step == S_END && cur > 0) {
        /* Back in the garage after his walk back (End): he is gone, his tools and props with him (the user: after a
           stop the men and all their objects disappear once back, whatever the car does, parked in its garage
           included; the game's still crew keeps its own rule). The End idle shown before his walk (the stop called
           off before he came out) is not reached that way: only after a step. */
        if (!(in->back_said & (1u << r))) {
            in->back_said |= 1u << r;
            crew_say("pitcrew: crew %d %s: back in the garage at t=%.2f: gone%s", slot, ro->name, v->now, ro->props[0] ? ", his props with him" : "");
        }
        if (ro->rig && in->trolley) {
            crew_trolley_hide(in->trolley);
            trolley_report(in, ro, slot);
        }
        return;
    }
    in->back_said &= ~(1u << r);
    pose_at(ro, &seg[cur], v->now, g_local);
    if (cur > 0 && m->blend_a != seg[cur].a) {
        m->blend_a = seg[cur].a;
        m->blend_len = blend_length(ro, seg, cur);
    }
    if (cur > 0 && v->now - seg[cur].a < m->blend_len) {
        /* from the last step's pose (an idle going on meanwhile, a gesture where it ended); his hips and legs (his
           place on the ground: Node.legs) from where the last step ended over BLEND alone, his feet planted as a walk
           sets off */
        float u = minf((v->now - seg[cur].a) / BLEND, 1.0f), wl = u * u * (3 - 2 * u);
        w = (v->now - seg[cur].a) / m->blend_len;
        w = w * w * (3 - 2 * w);
        prev_pose(ro, seg, cur, v->now, g_prev);
        pose_at(ro, &seg[cur - 1], seg[cur].a, g_tmp_pose);
        for (i = 0; i < g_set.nodes; i++) {
            int legs = g_set.node[i].legs;
            float *o = g_local + i * 10, *p = (legs ? g_tmp_pose : g_prev) + i * 10, d, l, wi = legs ? wl : w;
            int k;
            for (k = 0; k < 3; k++) o[k] = p[k] + (o[k] - p[k]) * wi;
            d = o[3] * p[3] + o[4] * p[4] + o[5] * p[5] + o[6] * p[6];
            for (k = 3; k < 7; k++) o[k] = p[k] + ((d < 0 ? -o[k] : o[k]) - p[k]) * wi;
            l = sqrtf(o[3] * o[3] + o[4] * o[4] + o[5] * o[5] + o[6] * o[6]);
            for (k = 3; k < 7 && l > 1e-9f; k++) o[k] /= l;
        }
    }
    /* (his waits' sway and head turns eased in and out over the blend from one step to the next) */
    idle = (float)crew_life_idle(seg[cur].step);
    if (cur > 0 && w < 1.0f) {
        float was = (float)crew_life_idle(seg[cur - 1].step);
        idle = was + (idle - was) * w;
    }
    crew_life_at(&life, slot, r, v->now, idle);
    crew_life_glance(in, r, v->now, &life);
    for (i = 0; i < g_set.nodes; i++) {
        int nd = g_set.order[i];
        float L[16];
        if (nd < 0) continue;
        crew_life_turn(&life, nd, g_local + nd * 10);
        m_trs(L, g_local + nd * 10, g_local + nd * 10 + 3, g_local + nd * 10 + 7);
        if (g_set.node[nd].parent >= 0) m_mul(g_world + nd * 16, g_world + g_set.node[nd].parent * 16, L);
        else memcpy(g_world + nd * 16, L, sizeof(L));
    }
    /* its place: the reference car's anchor on the real car's (x and z), mirrored for a garage on the left; the
       set's frame is glTF's (z front), the stall's z is back */
    model_at(in, ro, r, v->now, seg, n, hub, m->model, slot);
    /* the GT set's own men: the fuel man's nozzle on the real filler, a gun man's gun on the real nut, the windscreen
       man's hands on the real glass, the damage crew's pieces in their hands */
    if (ro->kind >= K_SCREEN || ro->kind == K_FUEL || ro->kind == K_GUN) jobs_reach(in, ro, r, m, &seg[cur]);
    /* his hands on what they hold (crew_hold.c: a tool, the board; a wheel or a piece once they are drawn) */
    hold_pose(in, ro, r, m, seg, cur, w, slot);
    /* his feet where they came down while his place moves under him (crew_feet.c) */
    feet_keep(in, m);
    /* port tool: his tool on the real car, his bones against the car's ways, the fast lane and the glass (journal) */
    if (JOURNAL(slot)) tool_journal(in, ro, r, hub, slot);
    if (JOURNAL(slot)) checks_man(in, ro, r, m, seg[cur].step);
    if (g_pose_dump && slot == 0 && v->started) pose_dump(r, v->now);
    /* the palettes of its chunks */
    man_palettes(m, ro);
    /* The set's glTF faces (counter-clockwise, right-handed) come out as the game's meshes' with z turned (checked in
       the picture: the men lit by the sun, seen from outside); a mirrored crew turns them over. */
    m->flip = in->mirror;
    man_centre(m, ro);
    crew_life_moved(m, v->now);
    if (in->trolley) man_top(ro, m);
    /* his garage idle and his walk back (Back, or Cancel from his post) never through the car: a car parked in its
       garage (he is gone once back) */
    if (seg[cur].step == S_GARAGE || seg[cur].step == S_BACK || seg[cur].step == S_CANCEL) {
        man_clear(in, m, slot, r);
    } else {
        /* out of the garage's steps (out to the car again): a later walk back starts afresh */
        m->push_side = -1;
        m->push = m->push_w[0] = m->push_w[1] = 0;
    }
    /* its props from the first of its PropsSteps on, until he is gone (back in the garage, or the crew's end): the
       fuel rig is put out when the fuel man first comes out and goes with him */
    m->props_on = !ro->props[0];
    for (s = 0; s <= cur && !m->props_on; s++) m->props_on = (int)((ro->prop_steps >> seg[s].step) & 1u);
    if (ro->props[0] && m->props_on != m->props_said && JOURNAL(slot)) {
        /* port tool: when a role's props show and go (journal) */
        m->props_said = m->props_on;
        crew_say("pitcrew: crew %d %s: its props (%s) %s at t=%.2f (%s)", slot, ro->name, ro->props, m->props_on ? "shown" : "hidden", v->now,
            k_step[seg[cur].step]);
    }
    /* the sphere the views test: round him (and his fuel trolley: trolley_frame) */
    v3_copy(m->vis, m->centre);
    m->vis_r = 1.8f;
    /* port tool: his parts and tools against the others' (journal) */
    if (JOURNAL(slot)) bodies_man(in, r, m);
    trolley_frame(in, ro, m, &seg[cur], v->now, slot);
    m->on = 1;
    if (!v->started) {
        /* port tool: before the service the men stand in the stall's frame, wherever the car is */
        float dx = m->model[12] - v->stall[9], dz = m->model[14] - v->stall[11], dm = sqrtf(dx * dx + dz * dz);
        if (dm > in->pre_man) {
            in->pre_man = dm;
            in->pre_who = r;
        }
        if (v->away > in->pre_car) in->pre_car = v->away;
    }
}

/* An instance's view for this frame (crew_set: a car's own instance, then its mate). */
static void inst_set(Inst *in, int slot, const CrewView *v) {
    CrewView vv;
    float hub[4][3];
    /* (the drawing's thread only: the men's plans kept off the stack, large) */
    static Seg segs[ROLES_MAX][SEGS];
    int nseg[ROLES_MAX];
    int r, mode = crew_drawn_level();
    uint64_t t0;
    if (v && v->shown && in->live && !new_call(in, v) && (v->ended || in->t_cut > 0 || v->now >= in->v.now - 1.0f))
        v = stop_cut(in, slot, mode, v, &vv);
    /* the frame's second view of the same clock (the rear view's capture, then the main one's): its men as posed */
    if (v && v->shown && v->drawn && v->near && in->live && in->posed && v->now == in->pose_clock) return;
    if (in->live) set_use(in->set);
    if (v) {
        in->tc_now = v->now;
        in->tc_have |= 1;
    }
    in->posed = 0;
    if (!v || !v->shown) {
        crew_gone(in, slot, v);
        return;
    }
    t0 = prof_now();
    if (!in->live || v->now < in->v.now - 1.0f || new_call(in, v)) crew_call(in, slot, v);
    /* the car's approach (the lollipop man's guide): as the simulation took it (crew_min_stop's), else this frame's */
    if (!in->t_app && v->app > 0 && v->app <= v->now) in->t_app = v->app;
    if (!in->t_app && v->app < 0 && v->state == 2 && v->approach >= 0 && v->approach < 30.0f) in->t_app = v->now;
    if (!in->t_left && !in->t_cut && v->started && v->now >= v->release && v->away > LEAVE_M) {
        /* The car has left the stall, out of the lane or into its garage (the AI's stop of the player's car ends there,
           the game's state 4; Escape): the men go back (the user: before, they stayed at their posts while the car
           stood in its garage). Their garage idles stand where a car parked in its garage is: each man is moved out of
           the car's box (man_clear). The game's still crew keeps its own rule (manual "The crew once the player's car
           is placed again in its garage (the game's rule)"). */
        in->t_left = v->now;
        crew_say("pitcrew: crew %d: the car has left the stall at t=%.2f (%.1f m, %.1f m from its garage spot%s), %.2f s after the release: the men go back",
            slot, v->now, v->away, v->garage_dist, v->garage_dist >= 0 && v->garage_dist < GARAGED_M ? ": in its garage" : "", v->now - v->release);
    }
    if (v->started) in->stopgo = v->stopgo;
    in->v = *v;
    feet_car_motion(in);
    crew_guide_start(in);
    jobs_view(in);
    if (v->started) crew_started(in, v);
    crew_segments(in, v, mode, segs, nseg);
    crew_life_phases(slot, segs, nseg);
    if (slot != 0) journal_stop(in, slot, mode);
    if (!v->drawn || (!v->near && !g_pose_all)) {
        /* the game's crew still shown, out of the views (the monitor, a replay), or an AI car's crew beyond the game's
           crew's LOD distance: its stop goes on, unseen, unposed */
        int k;
        for (k = 0; k < ROLES_MAX; k++) in->man[k].on = 0;
        g_p_pose_us += prof_now() - t0;
        return;
    }
    in->posed = 1;
    in->pose_clock = v->now;
    g_p_posed++;
    if (slot == 0) journal_stop(in, slot, mode);
    real_hubs(in, hub);
    lift_journal(in, slot);
    real_frame(in);
    if (!in->turn_ok) front_turns(in, hub, slot);
    /* the men out of the moving cars' ways (crew_feet.c: what the eye sees only) */
    feet_yields(in);
    if (!in->hubs_said && v->started && JOURNAL(slot)) {
        /* port tool: the wheel men go to the real car's hubs (the physics' wheel centres), the set's own given beside */
        in->hubs_said = 1;
        places_journal(in, slot, segs, nseg);
        crew_say("pitcrew: crew %d hubs (set frame, x left z front) real/set: FL %.2f,%.2f / %.2f,%.2f  FR %.2f,%.2f / %.2f,%.2f  RL %.2f,%.2f / %.2f,%.2f  "
            "RR %.2f,%.2f / %.2f,%.2f", slot, hub[0][0], hub[0][2], g_set.hub[0][0], g_set.hub[0][2], hub[1][0], hub[1][2], g_set.hub[1][0],
            g_set.hub[1][2], hub[2][0], hub[2][2], g_set.hub[2][0], g_set.hub[2][2], hub[3][0], hub[3][2], g_set.hub[3][0], g_set.hub[3][2]);
    }
    for (r = 0; r < g_set.nroles; r++) man_pose(in, v, slot, mode, r, segs[r], nseg[r], hub);
    if (!v->started && !(in->pre_said & 2) && v->away > 50.0f && v->now > in->t_call + 5.0f && JOURNAL(slot)) {
        /* port tool: the crew out for 5 s while the car is far: where the men are (journal once a stop) */
        in->pre_said |= 2;
        crew_say("pitcrew: crew %d called with the car %.1f m from the stall's mark: the men's frames at most %.2f m from the mark (%s): %s", slot, v->away,
            in->pre_man, g_set.role[in->pre_who].name, in->pre_man < 3.0f ? "the men stay at the stall" : "A MAN MOVED WITH THE CAR");
    }
    if (v->started && !(in->pre_said & 1) && JOURNAL(slot)) {
        in->pre_said |= 1;
        /* an anchor moves a man's frame by the car's own measures only (well under 3 m); more is the car's place leaking in */
        crew_say("pitcrew: crew %d before the service: the men's frames at most %.2f m from the stall's mark (%s), the car up to %.1f m from it: %s", slot,
            in->pre_man, g_set.role[in->pre_who].name, in->pre_car, in->pre_man < 3.0f ? "the men stayed at the stall" : "A MAN MOVED WITH THE CAR");
    }
    objects_frame(in, slot, segs, nseg, hub);
    jobs_frame(in, slot, segs, nseg);
    g_p_pose_us += prof_now() - t0;
}

void crew_set(int slot, const CrewView *v) {
    Inst *in;
    int mate;
    if (!crew_active() || slot < 0) return;
    in = inst_of(slot, v && v->shown);
    if (!in) return;
    inst_set(in, slot, v);
    /* A set of Mods/PitCrew completed by the pack's men ([Set] Complete=, crew_mods.c): its mate, the pack's set's
       lent men, made at the first call that needs it and fed the same view; gone with its car's own (in never moves:
       inst_of). */
    mate = in->live ? crew_mods_mate(in->set) : -1;
    if (mate >= 0 && !in->mate) {
        in->mate = calloc(1, sizeof(Inst));
        if (in->mate) in->mate->owner = in;
    }
    if (in->mate) inst_set(in->mate, slot, mate >= 0 ? v : 0);
}
static void man_clear(Inst *in, Man *m, int slot, int r) {
    const CrewView *v = &in->v;
    const float *M = v->car_m;
    float q[3], lx, lz, pen[4], dx[2], wx, wz;
    int s, best = 0, i;
    if (!v->box_ok || (in->t_cut > 0 && v->away >= 0 && v->away <= LEAVE_M)) return;
    for (i = 0; i < 3; i++) q[i] = m->centre[i] - M[12 + i];
    /* in the car's model axes (x left, z back) */
    lx = q[0] * M[0] + q[1] * M[1] + q[2] * M[2];
    lz = q[0] * M[8] + q[1] * M[9] + q[2] * M[10];
    pen[0] = v->box_hi[0] + CLEAR_M - lx; /* out by its left side */
    pen[1] = lx - (v->box_lo[0] - CLEAR_M); /* its right */
    pen[2] = lz - (v->box_lo[2] - CLEAR_M); /* its front (z back) */
    pen[3] = v->box_hi[2] + CLEAR_M - lz;  /* its rear */
    if (m->push_side < 0) {
        if (pen[0] <= 0 || pen[1] <= 0 || pen[2] <= 0 || pen[3] <= 0) return;
        for (s = 1; s < 4; s++) {
            if (pen[s] < pen[best]) best = s;
        }
        m->push_side = best;
        if (JOURNAL(slot)) crew_say("pitcrew: crew %d %s: in the car's place in the garage at t=%.2f: moved out by its %s", slot, g_set.role[r].name, v->now,
            best == 0 ? "left" : best == 1 ? "right" : best == 2 ? "front" : "rear");
    }
    s = m->push_side;
    if (pen[0] > 0 && pen[1] > 0 && pen[2] > 0 && pen[3] > 0 && pen[s] > m->push) m->push = pen[s];
    if (m->push <= 0) return;
    {
        /* not into a man already moved out (the roles in order): further out by SPACE_M while he would stand within
           SPACE_M of one */
        int j, again = 1, tries = 0;
        while (again && tries++ < 8) {
            again = 0;
            for (j = 0; j < r; j++) {
                const Man *o = &in->man[j];
                float ex, ez, wx2, wz2, dd;
                if (!o->on || o->push <= 0) continue;
                ex = s == 0 ? 1.0f : s == 1 ? -1.0f : 0.0f;
                ez = s == 2 ? -1.0f : s == 3 ? 1.0f : 0.0f;
                wx2 = m->centre[0] + (ex * M[0] + ez * M[8]) * m->push - o->centre[0];
                wz2 = m->centre[2] + (ex * M[2] + ez * M[10]) * m->push - o->centre[2];
                dd = sqrtf(wx2 * wx2 + wz2 * wz2);
                if (dd < SPACE_M) {
                    m->push += SPACE_M - dd + 0.01f;
                    again = 1;
                }
            }
        }
    }
    /* the push along the side's direction in the world */
    dx[0] = s == 0 ? 1.0f : s == 1 ? -1.0f : 0.0f;
    dx[1] = s == 2 ? -1.0f : s == 3 ? 1.0f : 0.0f;
    wx = (dx[0] * M[0] + dx[1] * M[8]) * m->push;
    wz = (dx[0] * M[2] + dx[1] * M[10]) * m->push;
    m->push_w[0] = wx;
    m->push_w[1] = wz;
    m->model[12] += wx;
    m->model[14] += wz;
    m->centre[0] += wx;
    m->centre[2] += wz;
    m->ground[0] += wx;
    m->ground[2] += wz;
}

/* ---- drawing ---- */

/* The processor's skinning of a chunk for an instance: its vertices in the model's space, into its buffer (once a
   frame). */
static void cpu_skin(Chunk *c, Man *m, int mc, const float *pal) {
    unsigned frame = glview_frame_number();
    int i, k;
    GmtPrim prim;
    if (m->dvbo[mc] && m->dframe[mc] == frame) return;
    for (i = 0; i < c->vcount; i++) {
        const float *s = c->bind + (size_t)i * 8;
        const uint8_t *jw = c->jw + (size_t)i * 8;
        float *o = c->scratch + (size_t)i * 8;
        o[0] = o[1] = o[2] = o[3] = o[4] = o[5] = 0;
        for (k = 0; k < 4; k++) {
            const float *m = pal + jw[k] * 12;
            float wt = (float)jw[4 + k] * (1.0f / 255.0f);
            if (jw[4 + k] == 0) continue;
            o[0] += (m[0] * s[0] + m[1] * s[1] + m[2] * s[2] + m[3]) * wt;
            o[1] += (m[4] * s[0] + m[5] * s[1] + m[6] * s[2] + m[7]) * wt;
            o[2] += (m[8] * s[0] + m[9] * s[1] + m[10] * s[2] + m[11]) * wt;
            o[3] += (m[0] * s[3] + m[1] * s[4] + m[2] * s[5]) * wt;
            o[4] += (m[4] * s[3] + m[5] * s[4] + m[6] * s[5]) * wt;
            o[5] += (m[8] * s[3] + m[9] * s[4] + m[10] * s[5]) * wt;
        }
        o[6] = s[6];
        o[7] = s[7];
    }
    memset(&prim, 0, sizeof(prim));
    prim.verts = c->scratch;
    prim.vcount = c->vcount;
    rvert_write(&prim, &g_set.mats[c->mat].r, 0, c->out);
    if (!m->dvbo[mc]) m->dvbo[mc] = gfx_buf_new();
    if (gfx_buf_data(m->dvbo[mc], GFX_VERTICES, (size_t)c->vcount * (size_t)c->stride, c->out, 1, "pit crew (processor)")) m->dframe[mc] = frame;
}

static void draw_blobs(const CrewDrawCtx *ctx) {
    int i, r;
    gfx_basic_modelview(ctx->ffp_view);
    gfx_basic_bind(g_crew_sets[0].blob);
    gfx_basic_texture(1);
    gfx_basic_lighting(0);
    gfx_basic_color(1, 1, 1, 0.55f);
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_depth_write(0);
    gfx_depth_func(GFX_LEQUAL);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_arrays_off(GFX_ARR_NRM | GFX_ARR_COL);
    for (i = 0; i < 2 * g_ninst; i++) {
        const Inst *in = inst_at(i / 2, i % 2);
        if (!in || !in->live || !in->posed) continue;
        set_use(in->set);
        for (r = 0; r < g_set.nroles; r++) {
            const Man *m = &in->man[r];
            static const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
            static const float uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
            float xyz[12], h = 0.45f;
            if (!m->on) continue;
            xyz[0] = m->ground[0] - h;
            xyz[1] = m->ground[1];
            xyz[2] = m->ground[2] - h;
            xyz[3] = m->ground[0] + h;
            xyz[4] = m->ground[1];
            xyz[5] = m->ground[2] - h;
            xyz[6] = m->ground[0] + h;
            xyz[7] = m->ground[1];
            xyz[8] = m->ground[2] + h;
            xyz[9] = m->ground[0] - h;
            xyz[10] = m->ground[1];
            xyz[11] = m->ground[2] + h;
            if (ctx->visible && !ctx->visible(m->ground, h * 1.5f)) continue;
            gfx_basic_client(xyz, uv);
            gfx_draw_indexed_client(idx, 6);
        }
    }
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_basic_lighting(1);
    gfx_basic_color(1, 1, 1, 1);
    gfx_depth_write(1);
    gfx_depth_func(GFX_LESS);
    gfx_blend(0);
}

void crew_hold(int slot, int near) {
    Inst *in = inst_of(slot, 0);
    CrewView v;
    if (!crew_active() || !in || !in->live) return;
    /* its last view (the same clock: crew_set keeps a pose made at it, and nothing of the stop moves; the session's
       clock, without what a walk back across a new session added to it) */
    v = in->v;
    v.now -= in->clock_off;
    v.shown = 1;
    v.drawn = 1;
    v.near = near;
    crew_set(slot, &v);
}

void crew_draw(const CrewDrawCtx *ctx) {
    int i, r, c, any = 0, all = 0;
    uint64_t t0;
    /* A program's own people and things drawn in the same passes (addon.h). */
    addon_draw_scene(ctx);
    if (!crew_active() || !ctx || !ctx->view_mv) return;
    t0 = prof_now();
    gfx_mark("animated pit crew", -1);
    for (i = 0; i < 2 * g_ninst; i++) {
        /* (each slot's instance, then its mate) */
        Inst *in = inst_at(i / 2, i % 2);
        int s = i / 2;
        if (!in || !in->live || !in->posed) continue;
        set_use(in->set);
        any = 0;
        for (r = 0; r < g_set.nroles; r++) {
            Man *m = &in->man[r];
            const Role *ro = &g_set.role[r];
            float mv[16];
            int base = 0;
            if (!m->on) continue;
            if (g_test_solo[0] && (s != g_test_slot || strcmp(ro->name, g_test_solo) != 0)) continue;
            if (ctx->visible && !ctx->visible(m->vis, m->vis_r)) continue;
            if (ctx->lod_ok && !ctx->lod_ok(m->centre)) continue;
            gfx_mat_mul(mv, ctx->view_mv, m->model);
            gfx_front_flip(m->flip);
            for (c = 0; c < ro->nchunk; c++) {
                Chunk *ch = &g_set.chunks[ro->chunk0 + c];
                Mat *mt = &g_set.mats[ch->mat];
                unsigned tex[RS_COUNT];
                static const float k_tint[4] = {1, 1, 1, 1};
                const float *pal = m->pal + base;
                base += ch->nb * 12;
                if (!ch->ibo || (ch->prop && !m->props_on)) continue;
                memset(tex, 0, sizeof(tex));
                /* crew.ini Livery=: the car's map of the material's slot when the car has one; else the material coloured
                   in its car's colours (~Pit Crew Team Colours, crew.ini TeamSuit= / TeamHelmet= / TeamTool=); else the set's own */
                if (mt->lv && in->v.livery[mt->lv - 1]) tex[RS_T0] = in->v.livery[mt->lv - 1];
                else {
                    unsigned team = team_tex(s, in->set, ch->mat);
                    tex[RS_T0] = team ? team : mt->tex;
                }
                gfx_cull(mt->r.cull);
                if (!g_set.cpu) {
                    if (!ch->vbo) continue;
                    gfx_bind_vertices(ch->vbo);
                    gfx_bind_indices(ch->ibo);
                    if (!shader_bind_skin(&mt->r, tex, k_tint)) continue;
                    shader_modelview(mv);
                    shader_arrays_skin(&mt->r, 0);
                    shader_bones(pal, ch->nb);
                } else {
                    if (c >= MAN_CHUNKS) continue;
                    cpu_skin(ch, m, c, pal);
                    if (!m->dvbo[c]) continue;
                    gfx_bind_vertices(m->dvbo[c]);
                    gfx_bind_indices(ch->ibo);
                    if (!shader_bind(&mt->r, tex, k_tint, 0)) continue;
                    shader_modelview(mv);
                    shader_arrays(&mt->r, 0);
                }
                gfx_draw_indexed(0, ch->icount);
                glview_count_draw(ch->icount / 3, 0);
                g_p_tris += (unsigned)(ch->icount / 3);
                g_p_draws++;
            }
            g_p_men++;
            any = all = 1;
        }
        if (any) g_p_inst++;
    }
    gfx_front_flip(0);
    gfx_cull(0);
    shader_unbind();
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    if (all && g_crew_sets[0].blob) draw_blobs(ctx);
    g_cur = &g_crew_sets[0];
    g_p_draw_us += prof_now() - t0;
}

void crew_prof_tail(char *out, size_t cap, int frames) {
    float f = frames > 0 ? 1.0f / (float)frames : 0.0f;
    int bones = 0, i, live = 0;
    if (!crew_active()) {
        snprintf(out, cap, "; animated crew: none");
        return;
    }
    for (i = 0; i < g_crew_sets[0].nodes; i++) bones += g_crew_sets[0].order[i] >= 0;
    for (i = 0; i < g_ninst; i++) live += g_inst[i] && g_inst[i]->live;
    snprintf(out, cap, "; animated crew %s%s: %d crews called, %.2f posed, %.2f instances %.2f men %.1f draws %.0f tris drawn, %d bones, poses %.3f ms, "
             "draws %.3f ms per frame (%s); team colours: %u cars, %d maps, %u KiB, %.1f ms this track",
             g_crew_sets[0].name, g_nsets > 1 ? " and its other kinds" : "", live, (float)g_p_posed * f, (float)g_p_inst * f, (float)g_p_men * f,
             (float)g_p_draws * f, (float)g_p_tris * f, bones, (float)g_p_pose_us / 1000.0f * f, (float)g_p_draw_us / 1000.0f * f,
             g_crew_sets[0].cpu ? "processor skinning" : "GPU skinning", g_team_cars, g_ntmaps, g_team_bytes / 1024u, (float)g_team_us / 1000.0f);
    g_p_inst = g_p_men = g_p_tris = g_p_draws = g_p_posed = 0;
    g_p_pose_us = g_p_draw_us = 0;
}
