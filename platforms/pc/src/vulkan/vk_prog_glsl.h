/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/*
 * The GLSL writers of the Vulkan renderer's programs (vk_prog_glsl.c), for vk_prog.c, which compiles their text: the
 * text as it grows, what every program begins with, the sun's functions, and each kind of program's shaders.
 */

#include "vk_int.h"

#include <stddef.h>

/* A GLSL text being written: p holds n characters and a zero, in cap bytes. */
typedef struct GlslText {
    char *p;
    size_t n, cap;
} GlslText;

/* printf's format added at the text's end (the text grows as needed; no memory: the program stops). */
void glsl_put(GlslText *s, const char *fmt, ...);
/* What every program shares: buffer references to the parameter blocks, the push constants, the bindless maps. */
void glsl_prelude(GlslText *s, int fragment, int basic);
/* The sun shadows' reading (sun_term and the functions it calls), for the programs of the screen's passes. */
extern const char k_sun_funcs[];

/* A program's shaders from its description; its HDR variant's fragment shader (~Tone Mapping). */
void vertex_glsl(const GfxProgDesc *k, GlslText *s);
void fragment_glsl(const GfxProgDesc *k, GlslText *s);
void fragment_hdr_glsl(const GfxProgDesc *k, GlslText *s);
/* The basic program (one per set of vertex arrays: variant), the depth-only passes' (v: VK_DEPTH_* bits). */
void basic_vertex_glsl(int variant, GlslText *s);
void basic_fragment_glsl(GlslText *s);
void depth_vertex_glsl(int v, GlslText *s);
void depth_fragment_glsl(GlslText *s);
/* The water on the active car's glass (~Rain Windscreen) and the rain drawn over a car's part (~Rain Car Wetness). */
void glass_vertex_glsl(GlslText *s);
void glass_fragment_glsl(GlslText *s);
void rain_over_vertex_glsl(GlslText *s);
void rain_over_fragment_glsl(GlslText *s);
