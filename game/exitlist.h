/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The functions the common code gives plat_at_exit (plat.h), as each platform keeps them: EXIT_LIST_MAX at most, each
   once, run in their order by plat_exit, each taken off the list before it runs. */
#define EXIT_LIST_MAX 4

typedef void (*ExitFn)(void);

static inline void exit_list_add(ExitFn list[EXIT_LIST_MAX], ExitFn fn) {
    int i;
    for (i = 0; i < EXIT_LIST_MAX; i++) {
        if (list[i] == fn) return;
        if (!list[i]) {
            list[i] = fn;
            return;
        }
    }
}

static inline void exit_list_run(ExitFn list[EXIT_LIST_MAX]) {
    int i;
    for (i = 0; i < EXIT_LIST_MAX; i++) {
        ExitFn fn = list[i];
        list[i] = 0;
        if (fn) fn();
    }
}
