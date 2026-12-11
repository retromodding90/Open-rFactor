/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The file name of the port's own file for a car's file given under its folder (an HDV under VehiclesDir, a GEN under
   GameData/Vehicles): its path without the extension, each separator or character a file name cannot hold as '_',
   then ".ini" ("Panoz\Esperante.hdv" -> "Panoz_Esperante.ini"); cut to cap. The steering files' and the wiper
   files' names (steer_file_name, wiper_file_name). */

#include <stddef.h>
#include <string.h>

static inline void car_file_ini_name(const char *rel, char *out, size_t cap) {
    size_t o = 0;
    const char *s = rel, *dot = strrchr(rel, '.');
    while (*s == '\\' || *s == '/') s++;
    for (; *s && (!dot || s < dot) && o + 5 < cap; s++) {
        char c = *s;
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            c = '_';
        out[o++] = c;
    }
    if (cap) {
        out[o] = 0;
        if (o + 5 <= cap) memcpy(out + o, ".ini", 5);
    }
}
