/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The standard output of a window program (rfpc.exe, Open-rFactor.exe: no console of their own): the file or the pipe
   it was given (the tests', the scripts'), else the console it was started from, when there is one. */

#include <windows.h>

#include <stdio.h>

static inline void orf_console(void) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    /* Its output given to a file or a pipe: the C library writes there already. Else the console it was started
       from. */
    if (h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
}
