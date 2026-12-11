/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* Why a reader refused, written into the caller's buffer when it gave one (why, cap); the text, or "line N: text" when
   the line is known (line > 0). */

#include <stddef.h>
#include <stdio.h>

static inline void reason_set(char *why, size_t cap, const char *text) {
    if (why && cap) snprintf(why, cap, "%s", text);
}

static inline void reason_at_line(char *why, size_t cap, const char *text, int line) {
    if (!why || !cap) return;
    if (line > 0) snprintf(why, cap, "line %d: %s", line, text);
    else snprintf(why, cap, "%s", text);
}
