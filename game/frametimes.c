/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The frames' durations (frametimes.h). Only the thread that ends the frames (the main one) calls it. */
#include "frametimes.h"

#include "plat.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SPAN_MOST (1 << 20) /* frames kept in a span at most (past it, the span's first ones only) */

static struct {
    uint64_t last_us; /* the last frame's end (0: none yet) */
    float *ms;        /* the span's frames, ms */
    int n, cap;
} F;

void frametimes_note(void) {
    uint64_t now = thread_now_us();
    if (F.last_us && F.n < SPAN_MOST) {
        if (F.n == F.cap) {
            int cap = F.cap ? F.cap * 2 : 4096;
            float *grown = realloc(F.ms, (size_t)cap * sizeof(float));
            if (!grown) {
                F.last_us = now;
                return;
            }
            F.ms = grown;
            F.cap = cap;
        }
        F.ms[F.n++] = (float)(now - F.last_us) / 1000.0f;
    }
    F.last_us = now;
}

int float_order(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* The value under which a share q of the sorted frames lie (nearest rank). */
static float percentile_of(const float *sorted, int n, double q) {
    int i = (int)(q * (double)n + 0.999999);
    if (i < 1) i = 1;
    if (i > n) i = n;
    return sorted[i - 1];
}

/* A frame's neighbours: the frames up to LOCAL_HALF before and after it. */
#define LOCAL_HALF 30

/* The value v put into the sorted window (n values, room for one more). */
static void window_add(float *w, int *n, float v) {
    int i = *n;
    while (i > 0 && w[i - 1] > v) {
        w[i] = w[i - 1];
        i--;
    }
    w[i] = v;
    (*n)++;
}

/* One value equal to v taken out of the sorted window. */
static void window_drop(float *w, int *n, float v) {
    int i = 0;
    while (i < *n && w[i] != v) i++;
    if (i == *n) return;
    memmove(w + i, w + i + 1, (size_t)(*n - i - 1) * sizeof(float));
    (*n)--;
}

/* The frames longer than their neighbours' median by more than 2 ms (a stutter, as against a cost that grows with what
   is drawn), and the most a frame was over that median. */
static int local_jumps(float *most) {
    float w[2 * LOCAL_HALF + 1];
    int n = 0, k, count = 0;
    *most = 0.0f;
    for (k = 0; k < F.n && k <= LOCAL_HALF; k++) window_add(w, &n, F.ms[k]);
    for (k = 0; k < F.n; k++) {
        float over = F.ms[k] - w[n / 2];
        count += over > 2.0f;
        if (over > *most) *most = over;
        /* the window moved on by one frame */
        if (k + LOCAL_HALF + 1 < F.n) window_add(w, &n, F.ms[k + LOCAL_HALF + 1]);
        if (k - LOCAL_HALF >= 0) window_drop(w, &n, F.ms[k - LOCAL_HALF]);
    }
    return count;
}

void frametimes_line(char *out, size_t cap, const char *what) {
    float median, *sorted, jump_most;
    int k, over = 0, jumps;
    if (F.n <= 0) {
        snprintf(out, cap, "frames %s: none", what);
        return;
    }
    sorted = malloc((size_t)F.n * sizeof(float));
    if (!sorted) {
        snprintf(out, cap, "frames %s: %d (no memory to sort them)", what, F.n);
        F.n = 0;
        return;
    }
    memcpy(sorted, F.ms, (size_t)F.n * sizeof(float));
    qsort(sorted, (size_t)F.n, sizeof(float), float_order);
    median = percentile_of(sorted, F.n, 0.5);
    for (k = 0; k < F.n; k++) over += F.ms[k] > median + 2.0f;
    jumps = local_jumps(&jump_most);
    snprintf(out, cap,
             "frames %s: %d, median %.2f ms, p99 %.2f ms, p99.9 %.2f ms, longest %.2f ms; %d over the median + 2 ms, "
             "%d over their neighbours' + 2 ms (the most %.2f ms over)",
             what, F.n, median, percentile_of(sorted, F.n, 0.99), percentile_of(sorted, F.n, 0.999),
             sorted[F.n - 1], over, jumps, jump_most);
    free(sorted);
    F.n = 0;
}
