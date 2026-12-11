/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The game's tree text files (osc.c): an OSC file as nodes of keys, values and children, and their readers. */
#pragma once

#include "common.h"

typedef struct OscNode {
    char *key;
    char *value;
    struct OscNode *child;
    struct OscNode *next;
} OscNode;

OscNode *osc_parse(const char *text);
void osc_free(OscNode *node);
const OscNode *osc_child(const OscNode *node, const char *key);
const char *osc_prop(const OscNode *node, const char *key);
int osc_tuple(const char *value, int *out, int max_out);
