/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* Small helpers on one number, written once. An inline function computes as the place that defines it, here in float:
   those made of comparisons or of a single operation per statement give the same float in the simulation's files that
   the PC evaluates at 53 bits (simeval.h) as anywhere else; lerpf, smooth01 and smoothstep chain several operations in
   one statement and serve outside them. A value that is not a number goes through clampf and clamp01 unchanged. */

static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static inline float clamp01(float v) {
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* v truncated toward zero to an integer, then kept within lo .. hi */
static inline int clamp_truncated(float v, int lo, int hi) {
    int i = (int)v;
    return i < lo ? lo : i > hi ? hi : i;
}

/* the larger, b when they are equal or one is not a number */
static inline float maxf(float a, float b) {
    return a > b ? a : b;
}

/* the smaller, b when they are equal or one is not a number */
static inline float minf(float a, float b) {
    return a < b ? a : b;
}

/* a + (b - a) t */
static inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

/* 3 x^2 - 2 x^3 of x kept within 0 .. 1 */
static inline float smooth01(float x) {
    x = clamp01(x);
    return x * x * (3.0f - 2.0f * x);
}

/* smooth01 of x's place from a (0) to b (1) */
static inline float smoothstep(float a, float b, float x) {
    return smooth01((x - a) / (b - a));
}

/* an angle brought within -pi .. pi by whole turns */
static inline float wrap_pi(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

/* a distance along a loop of length L brought within -L / 2 .. L / 2 by whole loops */
static inline float wrap_half(float d, float L) {
    while (d > 0.5f * L) d -= L;
    while (d < -0.5f * L) d += L;
    return d;
}

/* 1 when v is a power of two (1, 2, 4 ...) */
static inline int is_pow2(int v) {
    return v > 0 && (v & (v - 1)) == 0;
}

/* The port's own draw in 0 .. 1 (1 excluded), from the word of its sequence (never the game's rand(): gamerand.h): the
   word stepped as Numerical Recipes' linear congruential generator, then its top 24 bits. */
static inline float lcg_unit(unsigned *word) {
    *word = *word * 1664525u + 1013904223u;
    return (float)(*word >> 8) / 16777216.0f;
}

/* The port's other draw in 0 .. 1 (1 excluded), from the word of its sequence (never 0): the word stepped as
   Marsaglia's xorshift (shifts 13, 17, 5), then its top 24 bits. */
static inline float xorshift_unit(unsigned *word) {
    unsigned x = *word;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *word = x;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}
