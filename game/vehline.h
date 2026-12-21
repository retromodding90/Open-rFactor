/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The lines of a VEH as the car's load reads them (spin.c, spin_gen.c), for any reader of a VEH's keys on any thread
   (they touch nothing but their arguments). */
#pragma once

#include <stddef.h>

/* The line at cursor copied into line (cut to cap - 1 bytes), and the next line's start. */
const char *next_line(const char *cursor, char *line, size_t cap);
/* 1 for a // comment line. */
int comment_line(const char *line);
/* A key of the .veh, read as the catalogue reads it: 1 and its value in out when the line is "Key[ ]=[ ]value". */
int veh_key(const char *line, const char *key, char *out, size_t cap);
