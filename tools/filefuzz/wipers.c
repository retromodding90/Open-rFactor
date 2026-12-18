/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* filefuzz's target of the wiper file (game/wiperfile.c), which a mod brings beside its GEN: whatever comes, a file read
   holds its counts within its bounds, says the same once written and read again, and the arms of its two-arm blades
   (game/wiperarm.c) give placements that are numbers. Its seeds. */
#include "wiperarm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ff_wipers(const char *text);
const char *ff_wipers_seed(int k);

/* A rule of the reader's broken: said, and the run ends as at any fault. */
#define NEVER(broken) \
    do { \
        if (broken) { \
            fprintf(stderr, "filefuzz: the wiper file: %s\n", #broken); \
            abort(); \
        } \
    } while (0)

static void blade_within(const WiperBlade *b) {
    int m, n = 0;
    NEVER(b->nmesh < 0 || b->nmesh > WIPER_MESHES || b->nfaces < 0 || b->nfaces > WIPER_FACES_MAX);
    for (m = 0; m < b->nmesh; m++) n += b->mesh[m].n;
    NEVER(n != b->nfaces);
    for (m = 0; m < b->nfaces; m++)
        NEVER(b->role[m] >= WIPER_ROLES);
}

/* A glass waved in both directions, with a hole. */
static int waved_glass(void *ctx, const float p[3], const float up[3], float about, float *h, float n[3]) {
    (void)ctx;
    (void)about;
    if (p[0] > 0.4f) return 0;
    *h = 0.02f * sinf(p[0] * 7.0f) + 0.01f * cosf(p[1] * 5.0f);
    memcpy(n, up, 3 * sizeof(float));
    return isfinite(*h);
}

static int numbers(const float *v, int n) {
    int k;
    for (k = 0; k < n; k++)
        if (!isfinite(v[k])) return 0;
    return 1;
}

static void blade_arms(const WiperBlade *b) {
    float axis[3], a[2], m[16];
    WiperArms arms;
    int role, k, i;
    wiper_blade_turn(b, axis, a);
    memset(&arms, 0, sizeof(arms));
    if (!wiper_arms_make(&arms, b, axis, a[0], a[1], 0)) return;
    arms.rubbers = 1;
    for (i = 0; i < WIPER_RUBBER_POINTS; i++)
        for (k = 0; k < 3; k++) arms.rubber[0].p[i][k] = b->end[k] + (k == 1 ? 0.05f * (float)(i - 4) : 0.0f);
    (void)wiper_arms_lay(&arms, axis, waved_glass, 0);
    for (role = 0; role < WIPER_ROLES; role++)
        for (k = -1; k <= 5; k++) {
            wiper_arms_matrix(&arms, role, arms.from + (arms.to - arms.from) * (float)k * 0.25f, m);
            NEVER(!numbers(m, 16));
        }
}

int ff_wipers(const char *text) {
    enum { TEXT_MOST = 1 << 22 };
    static char *out, *out2;
    WiperFile f, g;
    size_t n;
    int k, ok;
    if (!out) out = malloc(TEXT_MOST);
    if (!out2) out2 = malloc(TEXT_MOST);
    if (!out || !out2) return 0;
    memset(&f, 0, sizeof(f));
    memset(&g, 0, sizeof(g));
    ok = wiper_file_parse(text, &f);
    if (ok) {
        NEVER(f.count < 0 || f.count > WIPER_BLADES_MAX || f.count > f.cap);
        NEVER(f.nglass < 0 || f.nglass > WIPER_GLASS_MAX);
        for (k = 0; k < f.count; k++) {
            blade_within(&f.blade[k]);
            if (f.blade[k].jointed) blade_arms(&f.blade[k]);
        }
        n = wiper_file_text(&f, out, TEXT_MOST);
        NEVER(!n || strlen(out) != n || !wiper_file_parse(out, &g) || g.count != f.count);
        for (k = 0; k < f.count; k++) {
            const WiperBlade *a = &f.blade[k], *b = &g.blade[k];
            if (a->kind != WIPER_MODE_MESH) continue; /* (the port's drawn blade: no faces written) */
            NEVER(a->nfaces != b->nfaces || a->jointed != b->jointed || a->link != b->link);
            NEVER(memcmp(a->face, b->face, sizeof(uint32_t) * (size_t)a->nfaces) != 0);
            NEVER(memcmp(a->role, b->role, (size_t)a->nfaces) != 0);
        }
        NEVER(!wiper_file_copy(&f, &g) || !wiper_file_same(&f, &g));
    }
    wiper_file_free(&f);
    wiper_file_free(&g);
    return ok;
}

const char *ff_wipers_seed(int k) {
    static const char *const seeds[] = {
        "; two arms, one blade over two meshes\r\n[Wipers]\r\nGEN=Cars\\One\\one.gen\r\nMode=Mesh\r\nCount=2\r\n[Blade1]\r\n"
        "Game=1\r\nView=Outside\r\nMesh=BODY.GMT\r\nFaces=4:21-36,4:51-76\r\nFirstArm=4:51-56,4:58\r\nSecondArm=4:25-36\r\n"
        "Pivot=(0.06, 0.29, -0.91)\r\nDoubleArm=1\r\nPivot2=(0.03, 0.29, -0.91)\r\nEnd=(-0.10, 0.45, -0.60)\r\n"
        "End2=(-0.14, 0.44, -0.61)\r\nAxis=(0.03, 0.87, -0.49)\r\nAngles=(-27.0, 65.0)\r\nRate=90.0\r\nReach=(0.18, 0.55)\r\n"
        "Width=0.012\r\n[Blade2]\r\nView=Cockpit\r\nMesh=A.GMT\r\nFaces=6:0-132\r\nMesh2=B.GMT\r\nFaces2=2:2-39\r\n"
        "FirstArm2=2:2-13\r\nDoubleArm=1\r\nLinkage=1\r\nOutsideBlade=1\r\n[Glass]\r\nOn=BODY.GMT:3\r\nOff=A.GMT:1\r\n",
        "[Wipers]\nMode=Shader\nCount=1\n[Blade1]\nPivot=(0, 0.5, -0.9)\nAxis=(0, 1, 0)\nRest=(1, 0, 0)\nAngles=(90, 0)\n"
        "Glass=rear\nDelay=0.5\nMove=(0, 0.01, 0)\nTurn=(0, 5, 0)\n// end\n"};
    return k >= 0 && k < (int)(sizeof(seeds) / sizeof(seeds[0])) ? seeds[k] : 0;
}
