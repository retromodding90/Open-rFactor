/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The program's command line (plat_command_line) as the game reads its words: 1 when word is there on its own (at the
   line's start or after a space or a quote, and before its end, a space or a quote), as +dedicated, +nowindow,
   +cartool and +wipertool are. */
int cmdline_has_word(const char *word);
