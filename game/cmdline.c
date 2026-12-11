/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The program's command line (cmdline.h): the words of rfpc.exe, dedicated.exe and cartool.exe. */
#include "cmdline.h"
#include "plat.h"

#include <string.h>

int cmdline_has_word(const char *w) {
    const char *c = plat_command_line(), *p = c;
    size_t n = strlen(w);
    while (c && (p = strstr(p, w)) != 0) {
        if ((p == c || p[-1] == ' ' || p[-1] == '"') && (p[n] == 0 || p[n] == ' ' || p[n] == '"')) return 1;
        p += n;
    }
    return 0;
}
