/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The frames' durations (a port tool, not in the game; PORTING_PC "The frames' durations and the threads'
   census"): the time from each frame's end to the next one's, every frame kept since the last line, and that line:
   how many frames, their median, their 99th and 99.9th percentiles, the longest, how many went past the median by more
   than 2 ms, and how many went past their neighbours' median (the 30 frames before and after) by more than 2 ms: a
   stutter, where the first count also takes a cost that grows with what is drawn. The averages of the "perf" lines
   hide a frame that stops the picture; these figures show it. */
#pragma once
#include <stddef.h>

/* A frame ended (the renderer's frame end, once a frame). */
void frametimes_note(void);
/* The line of the frames since the last one ("frames <what>: ..."), and a new span begun. */
void frametimes_line(char *out, size_t cap, const char *what);
/* qsort's order of floats, the smallest first (the frames' sort; the clouds' thresholds, sky_clouds.c). */
int float_order(const void *a, const void *b);
