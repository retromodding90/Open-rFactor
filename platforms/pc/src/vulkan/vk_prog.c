/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The programs of the Vulkan renderer (gfx.h "the game's programs"; rfvita docs/PORTING.md "Rendering interface" §3;
 * docs/PORTING_PC.md "Rendering (step C)"):
 *   - each GfxProgDesc is written as GLSL at run time (vk_prog_glsl.c), from the description alone, computing what §3
 *     says each family computes, step by step, with the PC's real cube maps (texture(samplerCube, R) in world space)
 *     and none of the Vita's own departures (longitude / latitude maps, three maps at most, trimmed uniforms);
 *   - the basic program (OpenGL's fixed function the game drew with: a map times a colour, the sun on the normal, the
 *     fog, the alpha test) is a GLSL program too, one per set of vertex arrays;
 *   - GLSL and the mods' HLSL are made into SPIR-V by glslang, loaded at run time from glslang.dll (the Vulkan SDK's,
 *     shipped beside rfpc.exe); the SPIR-V is kept in run/cache/spirv, keyed by the text and glslang's version, so a
 *     program is compiled once on a machine;
 *   - pipelines are made at their first draw from a cache keyed by program + blend + vertex layout + depth attachment
 *     (the other states are dynamic), and Vulkan's own pipeline cache is kept in run/cache/pipelines.bin.
 *
 * Conventions shared with vk_frame_draw.c: push constants (VkPush) hold the model-view, the GPU addresses of the
 * frame's and the material's parameter blocks (the basic program: its own block) and the texture word of each unit (its
 * place in the bindless table, its sampler); vertex locations are the port's arrays (0 position, 1 normal, 2 colour,
 * 3..6 uv pairs, 7 tangent, 8 binormal); the clip-space depth of OpenGL (-w..w) is mapped to Vulkan's (0..w) by every
 * vertex shader.
 */
#include "vk_int.h"
#include "vk_prog_glsl.h"

#include "fsutil.h"
#include "glview.h"
#include "hash.h"
#include "hlsl.h"
#include "plat.h"
#include "shaders.h"

#include "../platform/pc.h"

#include <glslang/Include/glslang_c_interface.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- glslang, loaded at run time ---- */

#define GLSLANG_FUNCS(X) X(glslang_initialize_process) X(glslang_get_version) X(glslang_shader_create) X(glslang_shader_delete) \
    X(glslang_shader_set_entry_point) X(glslang_shader_set_source_entry_point) \
    X(glslang_shader_preprocess) X(glslang_shader_parse) X(glslang_shader_get_info_log) X(glslang_program_create) X(glslang_program_delete) \
    X(glslang_program_add_shader) X(glslang_program_link) X(glslang_program_SPIRV_generate_with_options) X(glslang_program_SPIRV_get_size) \
    X(glslang_program_SPIRV_get) X(glslang_program_get_info_log) X(glslang_program_SPIRV_get_messages) X(glslang_shader_get_preprocessed_code)

#define GL_DECL(f) static __typeof__(&f) p_##f;
GLSLANG_FUNCS(GL_DECL)
#undef GL_DECL

static int g_glslang = -1; /* -1 not tried, 0 missing, 1 loaded */
static char g_glslang_version[64];
static glslang_resource_t g_res;
static int g_hits, g_compiled, g_kept, g_failed;
static VkPipelineLayout g_layout;
static VkPipelineCache g_cache;
static char g_cache_path[1024];

static void resources(void) {
    memset(&g_res, 0, sizeof(g_res));
    g_res.max_lights = 32;
    g_res.max_clip_planes = 6;
    g_res.max_texture_units = 32;
    g_res.max_texture_coords = 32;
    g_res.max_vertex_attribs = 64;
    g_res.max_vertex_uniform_components = 4096;
    g_res.max_varying_floats = 64;
    g_res.max_vertex_texture_image_units = 32;
    g_res.max_combined_texture_image_units = 80;
    g_res.max_texture_image_units = 32;
    g_res.max_fragment_uniform_components = 4096;
    g_res.max_draw_buffers = 32;
    g_res.max_vertex_uniform_vectors = 1024;
    g_res.max_varying_vectors = 32;
    g_res.max_fragment_uniform_vectors = 1024;
    g_res.max_vertex_output_vectors = 32;
    g_res.max_fragment_input_vectors = 32;
    g_res.min_program_texel_offset = -8;
    g_res.max_program_texel_offset = 7;
    g_res.max_clip_distances = 8;
    g_res.max_compute_work_group_count_x = 65535;
    g_res.max_compute_work_group_count_y = 65535;
    g_res.max_compute_work_group_count_z = 65535;
    g_res.max_compute_work_group_size_x = 1024;
    g_res.max_compute_work_group_size_y = 1024;
    g_res.max_compute_work_group_size_z = 64;
    g_res.max_compute_uniform_components = 1024;
    g_res.max_compute_texture_image_units = 16;
    g_res.max_compute_image_uniforms = 8;
    g_res.max_compute_atomic_counters = 8;
    g_res.max_compute_atomic_counter_buffers = 1;
    g_res.max_varying_components = 128;
    g_res.max_vertex_output_components = 128;
    g_res.max_geometry_input_components = 64;
    g_res.max_geometry_output_components = 128;
    g_res.max_fragment_input_components = 128;
    g_res.max_image_units = 8;
    g_res.max_combined_image_units_and_fragment_outputs = 8;
    g_res.max_combined_shader_output_resources = 8;
    g_res.max_image_samples = 0;
    g_res.max_vertex_image_uniforms = 0;
    g_res.max_fragment_image_uniforms = 8;
    g_res.max_combined_image_uniforms = 8;
    g_res.max_geometry_texture_image_units = 16;
    g_res.max_geometry_output_vertices = 256;
    g_res.max_geometry_total_output_components = 1024;
    g_res.max_geometry_uniform_components = 1024;
    g_res.max_geometry_varying_components = 64;
    g_res.max_tess_control_input_components = 128;
    g_res.max_tess_control_output_components = 128;
    g_res.max_tess_control_texture_image_units = 16;
    g_res.max_tess_control_uniform_components = 1024;
    g_res.max_tess_control_total_output_components = 4096;
    g_res.max_tess_evaluation_input_components = 128;
    g_res.max_tess_evaluation_output_components = 128;
    g_res.max_tess_evaluation_texture_image_units = 16;
    g_res.max_tess_evaluation_uniform_components = 1024;
    g_res.max_tess_patch_components = 120;
    g_res.max_patch_vertices = 32;
    g_res.max_tess_gen_level = 64;
    g_res.max_viewports = 16;
    g_res.max_combined_atomic_counters = 8;
    g_res.max_atomic_counter_bindings = 1;
    g_res.max_fragment_atomic_counter_buffers = 1;
    g_res.max_combined_atomic_counter_buffers = 1;
    g_res.max_atomic_counter_buffer_size = 16384;
    g_res.max_transform_feedback_buffers = 4;
    g_res.max_transform_feedback_interleaved_components = 64;
    g_res.max_cull_distances = 8;
    g_res.max_combined_clip_and_cull_distances = 8;
    g_res.max_samples = 4;
    g_res.max_dual_source_draw_buffers_ext = 1;
    g_res.limits.non_inductive_for_loops = 1;
    g_res.limits.while_loops = 1;
    g_res.limits.do_while_loops = 1;
    g_res.limits.general_uniform_indexing = 1;
    g_res.limits.general_attribute_matrix_vector_indexing = 1;
    g_res.limits.general_varying_indexing = 1;
    g_res.limits.general_sampler_indexing = 1;
    g_res.limits.general_variable_indexing = 1;
    g_res.limits.general_constant_matrix_vector_indexing = 1;
}

static int glslang_load(void) {
    char path[1024];
    wchar_t *w;
    HMODULE m;
    if (g_glslang >= 0) return g_glslang;
    g_glslang = 0;
    snprintf(path, sizeof(path), "%s/glslang.dll", pc_exe_dir());
    w = pc_wide(path);
    m = w ? LoadLibraryW(w) : 0;
    free(w);
    if (!m) {
        pc_log("vulkan: glslang.dll not found beside rfpc.exe: programs cannot be compiled (only those in run/cache/spirv)");
        return 0;
    }
#define GL_LOAD(f)                                                   \
    p_##f = (__typeof__(&f))(void (*)(void))GetProcAddress(m, #f); \
    if (!p_##f) {                                                    \
        pc_log("vulkan: glslang.dll lacks %s", #f);                 \
        return 0;                                                    \
    }
    GLSLANG_FUNCS(GL_LOAD)
#undef GL_LOAD
    p_glslang_initialize_process();
    {
        glslang_version_t v;
        p_glslang_get_version(&v);
        snprintf(g_glslang_version, sizeof(g_glslang_version), "glslang %d.%d.%d%s%s", v.major, v.minor, v.patch, v.flavor && v.flavor[0] ? "-" : "",
                 v.flavor ? v.flavor : "");
    }
    resources();
    pc_log("vulkan: %s loaded (programs written as GLSL and mods' HLSL made into SPIR-V at run time)", g_glslang_version);
    g_glslang = 1;
    return 1;
}

const char *vk_prog_glslang_version(void) {
    return g_glslang_version[0] ? g_glslang_version : "glslang ?";
}

/* ---- the SPIR-V cache (run/cache/spirv) ---- */

#define SPV_FORMAT "rfpc-spirv-2"

static void spv_path(const char *text, int stage, int hlsl, const char *entry, char *out, size_t cap) {
    uint64_t h = FNV1A64_START;
    char head[64];
    snprintf(head, sizeof(head), "%s %d %d", SPV_FORMAT, stage, hlsl);
    h = fnv1a64(h, head, strlen(head) + 1);
    h = fnv1a64(h, entry ? entry : "main", strlen(entry ? entry : "main") + 1);
    h = fnv1a64(h, text, strlen(text));
    snprintf(out, cap, "%s/spirv/%016llx.spv", plat_cache_dir(), (unsigned long long)h);
}

/* File: "RFPCSPV1", u32 key length, the key (format, glslang's version, stage, language, entry, text), u32 words, the
   words. Read only when the key is the same byte for byte (another text under the same hash is compiled again). */
static void spv_key(char **key, size_t *n, const char *text, int stage, int hlsl, const char *entry) {
    size_t tl = strlen(text), cap = tl + 256;
    *key = malloc(cap);
    if (!*key) return;
    *n = (size_t)snprintf(*key, cap, "%s|%s|%d|%d|%s|", SPV_FORMAT, vk_prog_glslang_version(), stage, hlsl, entry ? entry : "main");
    memcpy(*key + *n, text, tl);
    *n += tl;
}

static uint32_t *spv_read(const char *path, const char *key, size_t key_n, size_t *words) {
    uint8_t *data = 0;
    size_t size = 0;
    uint32_t kn, wn;
    uint32_t *out;
    if (!read_file(path, &data, &size)) return 0;
    if (size < 16 || memcmp(data, "RFPCSPV1", 8) != 0) {
        free(data);
        return 0;
    }
    memcpy(&kn, data + 8, 4);
    if ((size_t)kn != key_n || 12 + (size_t)kn + 4 > size || memcmp(data + 12, key, key_n) != 0) {
        free(data);
        return 0;
    }
    memcpy(&wn, data + 12 + kn, 4);
    if (16 + (size_t)kn + (size_t)wn * 4 != size || !wn) {
        free(data);
        return 0;
    }
    out = malloc((size_t)wn * 4);
    if (out) memcpy(out, data + 16 + kn, (size_t)wn * 4);
    free(data);
    *words = wn;
    return out;
}

static void spv_write(const char *path, const char *key, size_t key_n, const uint32_t *code, size_t words) {
    size_t size = 16 + key_n + words * 4;
    uint8_t *buf = malloc(size);
    uint32_t kn = (uint32_t)key_n, wn = (uint32_t)words;
    char dir[1024];
    if (!buf) return;
    memcpy(buf, "RFPCSPV1", 8);
    memcpy(buf + 8, &kn, 4);
    memcpy(buf + 12, key, key_n);
    memcpy(buf + 12 + key_n, &wn, 4);
    memcpy(buf + 16 + key_n, code, words * 4);
    snprintf(dir, sizeof(dir), "%s/spirv", plat_cache_dir());
    make_dirs(dir);
    if (write_file(path, buf, size)) __atomic_add_fetch(&g_kept, 1, __ATOMIC_RELAXED);
    free(buf);
}

/* Test option PipelineLog=1 (docs/PORTING_PC.md "The measure of the passes"): each program compiled from its GLSL and
   each pipeline a draw makes itself, their time, in the log. */
static int pipeline_log_on(void) {
    static int on = -1;
    if (on < 0) on = pc_setting_int("PipelineLog", 0) != 0;
    return on;
}

uint32_t *vk_spirv(const char *text, int stage, int hlsl, const char *entry, size_t *words, char *err, size_t cap) {
    char path[1024];
    char *key = 0;
    size_t key_n = 0;
    uint32_t *code;
    uint64_t t0 = thread_now_us();
    glslang_input_t in;
    glslang_shader_t *sh;
    glslang_program_t *pr;
    glslang_spv_options_t opt;
    glslang_stage_t st = stage ? GLSLANG_STAGE_FRAGMENT : GLSLANG_STAGE_VERTEX;
    int messages;
    if (err && cap) err[0] = 0;
    *words = 0;
    glslang_load();
    spv_key(&key, &key_n, text, stage, hlsl, entry);
    if (!key) return 0;
    spv_path(text, stage, hlsl, entry, path, sizeof(path));
    code = spv_read(path, key, key_n, words);
    if (code) {
        __atomic_add_fetch(&g_hits, 1, __ATOMIC_RELAXED);
        free(key);
        return code;
    }
    if (g_glslang != 1) {
        if (err && cap) snprintf(err, cap, "glslang.dll missing");
        free(key);
        return 0;
    }
    messages = GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT;
    if (hlsl) messages |= GLSLANG_MSG_READ_HLSL_BIT | GLSLANG_MSG_HLSL_DX9_COMPATIBLE_BIT | GLSLANG_MSG_HLSL_LEGALIZATION_BIT;
    memset(&in, 0, sizeof(in));
    in.language = hlsl ? GLSLANG_SOURCE_HLSL : GLSLANG_SOURCE_GLSL;
    in.stage = st;
    in.client = GLSLANG_CLIENT_VULKAN;
    in.client_version = GLSLANG_TARGET_VULKAN_1_3;
    in.target_language = GLSLANG_TARGET_SPV;
    in.target_language_version = GLSLANG_TARGET_SPV_1_6;
    in.code = text;
    in.default_version = hlsl ? 100 : 460;
    in.default_profile = GLSLANG_NO_PROFILE;
    in.messages = (glslang_messages_t)messages;
    in.resource = &g_res;
    sh = p_glslang_shader_create(&in);
    if (!sh) {
        free(key);
        return 0;
    }
    if (hlsl) {
        /* a mod's shader: its entry named by the GFX file, "main" in the SPIR-V (its bindings and locations are
           placed afterwards in the SPIR-V, vk_hlsl.c) */
        p_glslang_shader_set_entry_point(sh, "main");
        p_glslang_shader_set_source_entry_point(sh, entry ? entry : "main");
    }
    __atomic_add_fetch(&g_compiled, 1, __ATOMIC_RELAXED);
    if (!p_glslang_shader_preprocess(sh, &in) || !p_glslang_shader_parse(sh, &in)) {
        if (err && cap) snprintf(err, cap, "%s", p_glslang_shader_get_info_log(sh));
        p_glslang_shader_delete(sh);
        free(key);
        g_failed++;
        return 0;
    }
    pr = p_glslang_program_create();
    p_glslang_program_add_shader(pr, sh);
    if (!p_glslang_program_link(pr, messages)) {
        if (err && cap) snprintf(err, cap, "%s", p_glslang_program_get_info_log(pr));
        p_glslang_program_delete(pr);
        p_glslang_shader_delete(sh);
        free(key);
        g_failed++;
        return 0;
    }
    memset(&opt, 0, sizeof(opt));
    /* HLSL needs SPIRV-Tools' legalisation; GLSL is left to the driver's own optimiser */
    opt.disable_optimizer = hlsl ? false : true;
    opt.optimize_performance = hlsl ? true : false;
    p_glslang_program_SPIRV_generate_with_options(pr, st, &opt);
    *words = p_glslang_program_SPIRV_get_size(pr);
    code = *words ? malloc(*words * 4) : 0;
    if (code) p_glslang_program_SPIRV_get(pr, code);
    p_glslang_program_delete(pr);
    p_glslang_shader_delete(sh);
    if (code) spv_write(path, key, key_n, code, *words);
    free(key);
    if (pipeline_log_on())
        pc_log("vulkan: a %s program compiled in %.1f ms (%u words of SPIR-V)",
               hlsl ? "mod's HLSL" : stage ? "fragment" : "vertex", (double)(thread_now_us() - t0) / 1000.0,
               (unsigned)*words);
    return code;
}

/* A mod's HLSL as glslang's preprocessor leaves it (the GFX's defines applied, #if resolved): malloc'd, 0 on failure. */
char *vk_hlsl_preprocess(const char *text, int stage, char *err, size_t cap) {
    glslang_input_t in;
    glslang_shader_t *sh;
    char *out = 0;
    if (err && cap) err[0] = 0;
    if (glslang_load() != 1) {
        if (err && cap) snprintf(err, cap, "glslang.dll missing");
        return 0;
    }
    memset(&in, 0, sizeof(in));
    in.language = GLSLANG_SOURCE_HLSL;
    in.stage = stage ? GLSLANG_STAGE_FRAGMENT : GLSLANG_STAGE_VERTEX;
    in.client = GLSLANG_CLIENT_VULKAN;
    in.client_version = GLSLANG_TARGET_VULKAN_1_3;
    in.target_language = GLSLANG_TARGET_SPV;
    in.target_language_version = GLSLANG_TARGET_SPV_1_6;
    in.code = text;
    in.default_version = 100;
    in.default_profile = GLSLANG_NO_PROFILE;
    in.messages = (glslang_messages_t)(GLSLANG_MSG_READ_HLSL_BIT | GLSLANG_MSG_HLSL_DX9_COMPATIBLE_BIT | GLSLANG_MSG_ONLY_PREPROCESSOR_BIT);
    in.resource = &g_res;
    sh = p_glslang_shader_create(&in);
    if (!sh) return 0;
    if (p_glslang_shader_preprocess(sh, &in)) {
        const char *pp = p_glslang_shader_get_preprocessed_code(sh);
        out = pp ? xstrdup(pp) : 0;
    } else if (err && cap) {
        snprintf(err, cap, "%s", p_glslang_shader_get_info_log(sh));
    }
    p_glslang_shader_delete(sh);
    return out;
}

/* Test option ColdShaders=1 (rfpc.ini or --ColdShaders 1; docs/PORTING_PC.md "The measure of the passes"): every
   module carries a word of this run, an OpSourceExtension put before its debug and annotation instructions (SPIR-V's
   logical layout, section 2.4), which changes nothing it computes: the driver's own cache of compiled shaders then
   knows none of them, and each pipeline is compiled as on a player's first visit (the port's own caches emptied too:
   a new RunDir). The copy is the caller's to free; 0 when the option is off or without memory. */
static uint32_t *cold_copy(const uint32_t *code, size_t words, size_t *out_words) {
    static int cold = -1;
    static char word[32];
    size_t at = 5, slen, swords, n;
    uint32_t *out;
    if (cold < 0) {
        cold = pc_setting_int("ColdShaders", 0) != 0;
        snprintf(word, sizeof(word), "orf-cold-%llu", (unsigned long long)thread_now_us());
        if (cold)
            pc_log("vulkan: ColdShaders 1: every shader module marked \"%s\" (the driver compiles each anew)", word);
    }
    if (!cold || words < 5) return 0;
    while (at < words) {
        uint32_t op = code[at] & 0xFFFFu, len = code[at] >> 16;
        /* OpCapability, OpExtension, OpExtInstImport, OpMemoryModel, OpEntryPoint, OpExecutionMode(Id) come first */
        if (len == 0 || !(op == 17 || op == 10 || op == 11 || op == 14 || op == 15 || op == 16 || op == 331)) break;
        at += len;
    }
    if (at > words) return 0;
    slen = strlen(word) + 1;
    swords = 1 + (slen + 3) / 4;
    n = words + swords;
    out = calloc(n, 4);
    if (!out) return 0;
    memcpy(out, code, at * 4);
    out[at] = (uint32_t)(swords << 16) | 4u; /* OpSourceExtension */
    memcpy(out + at + 1, word, slen);
    memcpy(out + at + swords, code + at, (words - at) * 4);
    *out_words = n;
    return out;
}

VkShaderModule vk_shader_module(const uint32_t *code, size_t words) {
    VkShaderModuleCreateInfo ci;
    VkShaderModule m = 0;
    size_t cold_words = 0;
    uint32_t *cold = cold_copy(code, words, &cold_words);
    VkResult r;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = (cold ? cold_words : words) * 4;
    ci.pCode = cold ? cold : code;
    r = vkCreateShaderModule(VC.device, &ci, 0, &m);
    free(cold);
    return r == VK_SUCCESS ? m : 0;
}

/* ---- programs ---- */

enum { PROGS_MAX = 1024 };
static GfxProg *g_progs[PROGS_MAX];
static int g_nprogs;
/* The table's places taken and given back by the main thread and the models' load thread (vk_load.c); the draws read
   a program by the number it got once in place. */
static ThreadMutex g_progs_lock;
static int g_progs_lock_made;

static void progs_lock(void) {
    if (!g_progs_lock_made && thread_mutex_create(&g_progs_lock, "vk programs") == 0) g_progs_lock_made = 1;
    /* (a background thread at the frames' priority while it holds the table: plat.h thread_hold_begin) */
    thread_hold_begin();
    if (g_progs_lock_made) thread_mutex_lock(&g_progs_lock);
}

static void progs_unlock(void) {
    if (g_progs_lock_made) thread_mutex_unlock(&g_progs_lock);
    thread_hold_end();
}
static VkShaderModule g_basic_vs[VK_BASIC_VARIANTS], g_basic_fs;
/* the depth programs of the sun's cascades, and their SPIR-V kept */
static VkShaderModule g_depth_vs[VK_DEPTH_VARIANTS], g_depth_fs;
/* ~Rain Windscreen's water over the glass (glass_vertex_glsl; vk_glass_prog_ready) */
static VkShaderModule g_glass_vs, g_glass_fs;
/* ~Rain Car Wetness drawn over a draw whose program does not read it (rain_over_vertex_glsl; vk_rain_over_prog_ready) */
static VkShaderModule g_rover_vs, g_rover_fs;
static uint32_t *g_depth_vs_code[VK_DEPTH_VARIANTS], *g_depth_fs_code;
static size_t g_depth_vs_words[VK_DEPTH_VARIANTS], g_depth_fs_words;
/* the basic program's SPIR-V, kept for a device made again */
static uint32_t *g_basic_vs_code[VK_BASIC_VARIANTS], *g_basic_fs_code;
static size_t g_basic_vs_words[VK_BASIC_VARIANTS], g_basic_fs_words;

/* A GLSL text's module; its SPIR-V given to *keep (and its words) when asked, else freed. While the device is lost the
   module is not made (*module 0) but the SPIR-V is kept: the device made again makes it (vk_prog_remake). 0 when the
   text does not compile. */
static int module_of(const char *text, int stage, const char *what, VkShaderModule *module, uint32_t **keep, size_t *keep_words) {
    char err[1024];
    size_t words = 0;
    uint32_t *code = vk_spirv(text, stage, 0, "main", &words, err, sizeof(err));
    *module = 0;
    if (!code) {
        char line[1300];
        snprintf(line, sizeof(line), "shaders: %s %s does not compile: %s", what, stage ? "fragment" : "vertex", err);
        shaders_log(line);
        pc_log("%s", line);
        return 0;
    }
    if (vk_live()) {
        *module = vk_shader_module(code, words);
        if (!*module) {
            free(code);
            return 0;
        }
    }
    if (keep) {
        *keep = code;
        *keep_words = words;
    } else {
        free(code);
    }
    return 1;
}

int vk_prog_register(GfxProg *p) {
    int i;
    progs_lock();
    /* a number given back (vk_prog_free) is given again: the registry stays as large as the programs alive */
    for (i = 0; i < g_nprogs && g_progs[i]; i++) {
    }
    if (i < PROGS_MAX) {
        p->id = i + 1;
        g_progs[i] = p;
        if (i == g_nprogs) __atomic_store_n(&g_nprogs, i + 1, __ATOMIC_RELEASE);
    }
    progs_unlock();
    return i < PROGS_MAX;
}

int vk_prog_count(void) {
    return g_nprogs;
}

GfxProg *vk_prog_at(int i) {
    return i >= 0 && i < g_nprogs ? g_progs[i] : 0;
}

int vk_prog_alive(void) {
    int i, n = 0;
    for (i = 0; i < g_nprogs; i++) n += g_progs[i] != 0;
    return n;
}

/* The programs whose pixel differs when drawn into the world's HDR picture (~Tone Mapping): the materials'
   (fragment_glsl's end), the skies (game/sky.c: the sun and the light about it, the bolt; kind 15, its picture laid on
   the dome) and the drops on the screen and on the lens and the mirror (the picture they bend); the headlights'
   projections, the shadows and the port's other effects write the same either way. */
static int prog_has_hdr(const GfxProgDesc *d) {
    if (d->f.proj || d->f.shadow) return 0;
    return !d->f.sky || d->f.sky == 1 || d->f.sky == 3 || d->f.sky == 8 || d->f.sky == 9 || d->f.sky == 10 || d->f.sky == 15;
}

GfxProg *vk_prog_make(const GfxProgDesc *d, const char *what) {
    GlslText vs = {0}, fs = {0};
    GfxProg *p;
    int unit[RS_COUNT];
    /* Test switch TestNoShaders=1 (rfpc.ini or --TestNoShaders): no program is made, every material falls back to the
       basic program (as the word "noshaders" does in Vita3K). */
    if (pc_setting_int("TestNoShaders", 0)) return 0;
    p = calloc(1, sizeof(*p));
    if (!p) return 0;
    vertex_glsl(d, &vs);
    fragment_glsl(d, &fs);
    p->key = *d;
    {
        int ok = module_of(vs.p, 0, what, &p->vs, &p->vs_code, &p->vs_words) && module_of(fs.p, 1, what, &p->fs, &p->fs_code, &p->fs_words);
        free(vs.p);
        free(fs.p);
        if (!ok) p->vs_words = p->fs_words = 0;
    }
    if (p->vs_words && p->fs_words && vk_tone_on() && prog_has_hdr(d)) {
        /* its HDR variant (~Tone Mapping), made with it: the pipelines may be made ahead by a thread */
        GlslText hs = {0};
        fragment_hdr_glsl(d, &hs);
        if (!module_of(hs.p, 1, what, &p->fs_hdr, &p->fs_hdr_code, &p->fs_hdr_words)) p->fs_hdr_words = 0;
        free(hs.p);
    }
    if (!p->vs_words || !p->fs_words || !vk_prog_register(p)) {
        if (p->vs) vkDestroyShaderModule(VC.device, p->vs, 0);
        if (p->fs) vkDestroyShaderModule(VC.device, p->fs, 0);
        if (p->fs_hdr) vkDestroyShaderModule(VC.device, p->fs_hdr, 0);
        free(p->vs_code);
        free(p->fs_code);
        free(p->fs_hdr_code);
        free(p);
        return 0;
    }
    shader_prog_units(d, unit);
    p->cube_unit = d->f.cube ? unit[RS_CUBE] : -1;
    gfx_mat_identity(p->mv);
    /* (the pipelines' table is the main thread's: on the models' load thread, given to it, vk_load.c) */
    if (vk_load_thread()) vk_load_prog(p);
    else vk_pipeline_prewarm(p);
    return p;
}

void vk_prog_status(char *out, size_t cap) {
    snprintf(out, cap, "SPIR-V cache %d read, %d compiled, %d kept%s", g_hits, g_compiled, g_kept, g_failed ? " (some failed)" : "");
}

int vk_prog_cache_hits(void) {
    return g_hits;
}

void vk_prog_limits(char *out, size_t cap) {
    snprintf(out, cap, "shaders: Vulkan %s, 8 texture units a program (bindless table of %d), %s", VC.device_name, VK_TEX_MAX, vk_prog_glslang_version());
}

VkPipelineLayout vk_prog_layout(void) {
    return g_layout;
}

/* ---- pipelines ---- */

typedef struct PipeSlot {
    VkPipeKey key;
    VkPipeline pipe;
    int used;
    struct PipeJob *job; /* made in the background: waiting or done (vk_pipeline takes it) */
} PipeSlot;

static PipeSlot *g_pipes;
static unsigned g_pipe_cap, g_pipe_n;

static uint64_t key_hash(const VkPipeKey *k) {
    return fnv1a64(FNV1A64_START, k, sizeof(*k));
}

static VkFormat vertex_format(int f) {
    switch (f) {
    case VK_FMT_F2: return VK_FORMAT_R32G32_SFLOAT;
    case VK_FMT_F3: return VK_FORMAT_R32G32B32_SFLOAT;
    case VK_FMT_F4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case VK_FMT_SNORM4: return VK_FORMAT_R8G8B8A8_SNORM;
    case VK_FMT_UNORM4: return VK_FORMAT_R8G8B8A8_UNORM;
    default: return VK_FORMAT_R32G32B32_SFLOAT;
    }
}

static VkBlendFactor blend_factor(int d3d) {
    switch (d3d) {
    case GFX_ZERO: return VK_BLEND_FACTOR_ZERO;
    case GFX_ONE: return VK_BLEND_FACTOR_ONE;
    case GFX_SRC_COLOR: return VK_BLEND_FACTOR_SRC_COLOR;
    case GFX_INV_SRC_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case GFX_SRC_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
    case GFX_INV_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case GFX_DST_ALPHA: return VK_BLEND_FACTOR_DST_ALPHA;
    case GFX_INV_DST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case GFX_DST_COLOR: return VK_BLEND_FACTOR_DST_COLOR;
    case GFX_INV_DST_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case GFX_SRC_ALPHA_SAT: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: return VK_BLEND_FACTOR_ONE;
    }
}

/* A pipeline's description: every structure vkCreateGraphicsPipelines reads, kept together while it is made. */
typedef struct PipelineStates {
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription bind;
    VkVertexInputAttributeDescription attr[9];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia;
    VkPipelineViewportStateCreateInfo vp;
    VkPipelineRasterizationStateCreateInfo rs;
    VkPipelineMultisampleStateCreateInfo ms;
    VkPipelineDepthStencilStateCreateInfo ds;
    VkPipelineColorBlendAttachmentState cba;
    VkPipelineColorBlendStateCreateInfo cb;
    VkDynamicState dyn[10];
    VkPipelineDynamicStateCreateInfo dy;
    VkPipelineRenderingCreateInfo ri;
    VkFormat color;
} PipelineStates;

/* The key's shader modules and layout: a cascade's or the prepass's depth programs, the glass's water, the rain over a
   part, the basic program or a game program (its HDR variant into the world's picture). 0 when it has none. */
static int pipeline_shaders(const VkPipeKey *k, VkShaderModule *vs, VkShaderModule *fs, VkPipelineLayout *layout) {
    *vs = *fs = 0;
    *layout = g_layout;
    if (k->depth == 2 || k->depth == 3) {
        /* a sun cascade's depth: its own programs, a fragment only to cut by the alpha; the main view's depth prepass
           (vk_frame_prepass.c vk_prepass, depth 3): the same programs, never cut */
        int v = k->prog & ~VK_DEPTH_PROG;
        if (!(k->prog & VK_DEPTH_PROG) || v >= VK_DEPTH_VARIANTS) return 0;
        *vs = g_depth_vs[v];
        *fs = (v & VK_DEPTH_TESTED) ? g_depth_fs : 0;
        if (!*vs || ((v & VK_DEPTH_TESTED) && !*fs)) return 0;
    } else if (k->prog == VK_GLASS_PROG) {
        /* ~Rain Windscreen's water over the glass (glass_vertex_glsl), made at its first use (vk_glass_prog_ready) */
        *vs = g_glass_vs;
        *fs = g_glass_fs;
    } else if (k->prog == VK_RAIN_OVER_PROG) {
        /* ~Rain Car Wetness over a draw whose program does not read it (rain_over_vertex_glsl, vk_rain_over_prog_ready) */
        *vs = g_rover_vs;
        *fs = g_rover_fs;
    } else if (k->prog & 0x8000) {
        int v = k->prog & 0x7FFF;
        if (v >= VK_BASIC_VARIANTS) return 0;
        *vs = g_basic_vs[v];
        *fs = g_basic_fs;
    } else if (k->prog >= 1 && k->prog <= g_nprogs && g_progs[k->prog - 1]) {
        GfxProg *p = g_progs[k->prog - 1];
        *vs = p->vs;
        *fs = k->fmt != VK_COLOR_LDR && p->fs_hdr ? p->fs_hdr : p->fs;
        if (p->mod) *layout = vk_hlsl_layout();
    }
    return *vs && (*fs || k->depth == 2 || k->depth == 3);
}

/* The two stages, each entered at main. */
static void pipeline_stages(PipelineStates *s, VkShaderModule vs, VkShaderModule fs) {
    memset(s->st, 0, sizeof(s->st));
    s->st[0].sType = s->st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    s->st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    s->st[0].module = vs;
    s->st[0].pName = "main";
    s->st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    s->st[1].module = fs;
    s->st[1].pName = "main";
}

/* The key's vertex arrays (nine at most) from one binding whose stride is dynamic, as triangles. */
static void pipeline_vertex_input(PipelineStates *s, const VkPipeKey *k) {
    int i;
    memset(&s->bind, 0, sizeof(s->bind));
    s->bind.binding = 0;
    s->bind.stride = 0;
    s->bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    memset(s->attr, 0, sizeof(s->attr));
    for (i = 0; i < k->nattr && i < 9; i++) {
        s->attr[i].location = k->attr[i].loc;
        s->attr[i].binding = 0;
        s->attr[i].format = vertex_format(k->attr[i].fmt);
        s->attr[i].offset = k->attr[i].off;
    }
    memset(&s->vi, 0, sizeof(s->vi));
    s->vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    s->vi.vertexBindingDescriptionCount = 1;
    s->vi.pVertexBindingDescriptions = &s->bind;
    s->vi.vertexAttributeDescriptionCount = (uint32_t)(k->nattr > 9 ? 9 : k->nattr);
    s->vi.pVertexAttributeDescriptions = s->attr;
    memset(&s->ia, 0, sizeof(s->ia));
    s->ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    s->ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

/* The fixed states: one viewport and scissor, filled triangles, the pass's samples, the depth's test "<=", the key's
   blend; the dynamic ones (viewport, scissor, faces, depth's test and bias, the vertices' stride). */
static void pipeline_fixed_states(PipelineStates *s, const VkPipeKey *k) {
    static const VkDynamicState dyn[10] = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
        VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
    memset(&s->vp, 0, sizeof(s->vp));
    s->vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    s->vp.viewportCount = 1;
    s->vp.scissorCount = 1;
    memset(&s->rs, 0, sizeof(s->rs));
    s->rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    s->rs.polygonMode = VK_POLYGON_MODE_FILL;
    s->rs.lineWidth = 1.0f;
    /* a cascade keeps the casters beyond its near plane (toward the sun) at depth 0 */
    if (k->depth == 2 && VC.depth_clamp) s->rs.depthClampEnable = VK_TRUE;
    memset(&s->ms, 0, sizeof(s->ms));
    s->ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    /* the pass's samples: the screen's (FSAA as MSAA) or 1 (render targets: textures, as the game's) */
    s->ms.rasterizationSamples = k->samples > 1 ? (VkSampleCountFlagBits)k->samples : VK_SAMPLE_COUNT_1_BIT;
    memset(&s->ds, 0, sizeof(s->ds));
    s->ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    s->ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    memset(&s->cba, 0, sizeof(s->cba));
    s->cba.blendEnable = k->blend ? VK_TRUE : VK_FALSE;
    s->cba.srcColorBlendFactor = s->cba.srcAlphaBlendFactor = blend_factor(k->src);
    s->cba.dstColorBlendFactor = s->cba.dstAlphaBlendFactor = blend_factor(k->dst);
    if (s->cba.dstColorBlendFactor == VK_BLEND_FACTOR_SRC_ALPHA_SATURATE) {
        s->cba.dstColorBlendFactor = s->cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    }
    s->cba.colorBlendOp = s->cba.alphaBlendOp = VK_BLEND_OP_ADD;
    s->cba.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    memset(&s->cb, 0, sizeof(s->cb));
    s->cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    s->cb.attachmentCount = 1;
    s->cb.pAttachments = &s->cba;
    memcpy(s->dyn, dyn, sizeof(dyn));
    memset(&s->dy, 0, sizeof(s->dy));
    s->dy.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    s->dy.dynamicStateCount = 10;
    s->dy.pDynamicStates = s->dyn;
}

/* What the pass draws into (dynamic rendering): the key's colour format and the screen's depth, or depth only. */
static void pipeline_rendering(PipelineStates *s, const VkPipeKey *k) {
    s->color = vk_color_format(k->fmt);
    memset(&s->ri, 0, sizeof(s->ri));
    s->ri.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    s->ri.colorAttachmentCount = 1;
    s->ri.pColorAttachmentFormats = &s->color;
    s->ri.depthAttachmentFormat = k->depth ? VC.depth_format : VK_FORMAT_UNDEFINED;
    s->ri.stencilAttachmentFormat = k->depth && vk_depth_has_stencil() ? VC.depth_format : VK_FORMAT_UNDEFINED;
    if (k->depth == 2 || k->depth == 3) {
        /* a sun cascade, the depth prepass: depth only (the prepass's of the screen's format) */
        s->ri.colorAttachmentCount = 0;
        s->ri.pColorAttachmentFormats = 0;
        if (k->depth == 2) {
            s->ri.depthAttachmentFormat = VK_SUN_DEPTH_FORMAT;
            s->ri.stencilAttachmentFormat = VK_FORMAT_UNDEFINED;
        }
        s->cb.attachmentCount = 0;
        s->cb.pAttachments = 0;
    }
}

/* A pipeline made (any thread: nothing written but the pipeline cache, which Vulkan guards itself); *res the result. */
static VkPipeline pipeline_create(const VkPipeKey *k, VkResult *res) {
    VkShaderModule vs, fs;
    VkPipelineLayout layout;
    PipelineStates s;
    VkGraphicsPipelineCreateInfo ci;
    VkPipeline pipe = 0;
    VkResult r;
    if (!pipeline_shaders(k, &vs, &fs, &layout)) return 0;
    pipeline_stages(&s, vs, fs);
    pipeline_vertex_input(&s, k);
    pipeline_fixed_states(&s, k);
    pipeline_rendering(&s, k);
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    ci.pNext = &s.ri;
    ci.stageCount = fs ? 2 : 1;
    ci.pStages = s.st;
    ci.pVertexInputState = &s.vi;
    ci.pInputAssemblyState = &s.ia;
    ci.pViewportState = &s.vp;
    ci.pRasterizationState = &s.rs;
    ci.pMultisampleState = &s.ms;
    ci.pDepthStencilState = &s.ds;
    ci.pColorBlendState = &s.cb;
    ci.pDynamicState = &s.dy;
    ci.layout = layout;
    r = vkCreateGraphicsPipelines(VC.device, g_cache, 1, &ci, 0, &pipe);
    *res = r;
    return r == VK_SUCCESS ? pipe : 0;
}

static VkPipeline pipeline_made(const VkPipeKey *k, VkPipeline pipe, VkResult r) {
    if (!pipe) {
        if (r != VK_SUCCESS) pc_log("vulkan: pipeline of program %d not made (%s)", (int)k->prog, vk_result_name(r));
        return 0;
    }
    vk_stats.pipelines_made++;
    return pipe;
}

static void cache_save(int say);

/* ---- pipelines made ahead, in the background (docs/PORTING_PC.md §32) ----
   The keys the draws asked for are kept in run/cache/pipekeys.bin, each with its program's signature (its SPIR-V's,
   not its number, which depends on the order the programs are made in) in place of the program; when a program is made
   (a load: the track's, the cars' materials, a mod's shaders), the keys known for its signature are given to a thread
   that makes their pipelines while the load goes on (option PipelinesAhead, 1 by default). A draw that asks for a key
   still waiting takes it back and makes it itself, or waits for the one being made. The pipelines are the same objects
   the draw would have made (the same create info): only when they are made changes. A load also gives the threads the
   pipelines of every material it reads, known or not (gfx_prog_prepare: the first visit of a track, of the rain), and
   waits for them at its end (gfx_prog_prepared_wait; docs/PORTING_PC.md "Every pipeline prepared at the load"). */

/* the threads that make them: the processor's less one, eight at most, below the game's threads (a pipeline made for
   a model arriving while the game is driven never takes a frame's processor; under a loading screen the processor is
   theirs all the same) */
#define PIPE_THREADS_MAX 8

typedef struct PipeJob {
    VkPipeKey key;
    VkPipeline pipe;
    VkResult res;
    int taken, done; /* taken under the lock; done written by the builder (release) after pipe */
    struct PipeJob *next;
} PipeJob;

typedef struct KnownKey {
    uint64_t sig;  /* the program's signature (0: the basic program, whose key names its variant) */
    VkPipeKey key; /* prog 0 for a program's */
} KnownKey;

static struct {
    Thread thread[PIPE_THREADS_MAX];
    int nthreads;
    ThreadSema sema;
    ThreadMutex lock;
    int started, quit;
    PipeJob *head, *tail; /* the queue (under the lock) */
    int inflight;         /* jobs taken and not done (under the lock) */
    KnownKey *known;
    int nknown, capknown, dirty;
    char path[1024];
    unsigned made_main, made_ahead, taken_back, waited;
    uint64_t main_us, wait_us;
    /* the keys and the pipeline cache kept on the disk during the run, not only at its end (vk_prog_frame_end): the
       last pipeline made, the cache's copy asked of the thread, the copies made */
    uint64_t last_new_us;
    int save_cache;
    unsigned saves;
    /* the pipelines the loads gave (gfx_prog_prepare), the waits at their ends and their time */
    unsigned prepared, prep_waits, prep_logged;
    uint64_t prep_wait_us;
} BG;

static void bg_thread(void *arg) {
    (void)arg;
    for (;;) {
        PipeJob *j;
        VkResult r = VK_SUCCESS;
        VkPipeline pipe;
        int save = 0;
        thread_sema_wait(&BG.sema);
        if (BG.quit) break;
        thread_mutex_lock(&BG.lock);
        j = BG.head;
        if (j) {
            BG.head = j->next;
            if (!BG.head) BG.tail = 0;
            j->taken = 1;
            BG.inflight++;
        } else if (BG.save_cache) {
            /* the cache's copy once the queue is empty, counted as a job (bg_quiesce waits for it) */
            BG.save_cache = 0;
            BG.inflight++;
            save = 1;
        }
        thread_mutex_unlock(&BG.lock);
        if (save) {
            cache_save(0);
            thread_mutex_lock(&BG.lock);
            BG.inflight--;
            thread_mutex_unlock(&BG.lock);
            continue;
        }
        if (!j) continue;
        pipe = pipeline_create(&j->key, &r);
        j->pipe = pipe;
        j->res = r;
        thread_mutex_lock(&BG.lock);
        BG.inflight--;
        __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
        thread_mutex_unlock(&BG.lock);
    }
}

/* The queue emptied (its jobs stay with their slots) and the job being made waited for: the device can be let go of. */
static void bg_quiesce(void) {
    if (!BG.started) return;
    for (;;) {
        int busy;
        thread_mutex_lock(&BG.lock);
        BG.head = BG.tail = 0;
        busy = BG.inflight;
        thread_mutex_unlock(&BG.lock);
        if (!busy) break;
        thread_sleep_us(100);
    }
}

static uint64_t prog_sig(GfxProg *p) {
    if (!p->sig) {
        uint64_t h = fnv1a64(FNV1A64_START, &p->mod, sizeof(p->mod));
        if (p->vs_code) h = fnv1a64(h, p->vs_code, p->vs_words * 4u);
        if (p->fs_code) h = fnv1a64(h, p->fs_code, p->fs_words * 4u);
        p->sig = h ? h : 1u;
    }
    return p->sig;
}

static void known_add(const VkPipeKey *k) {
    KnownKey e;
    int i;
    memset(&e, 0, sizeof(e));
    e.key = *k;
    if (!(k->prog & 0x8000)) {
        if (k->prog < 1 || k->prog > g_nprogs || !g_progs[k->prog - 1]) return;
        e.sig = prog_sig(g_progs[k->prog - 1]);
        e.key.prog = 0;
    }
    for (i = 0; i < BG.nknown; i++) {
        if (BG.known[i].sig == e.sig && memcmp(&BG.known[i].key, &e.key, sizeof(e.key)) == 0) return;
    }
    if (BG.nknown >= BG.capknown) {
        int cap = BG.capknown ? BG.capknown * 2 : 256;
        KnownKey *n = realloc(BG.known, (size_t)cap * sizeof(KnownKey));
        if (!n) return;
        BG.known = n;
        BG.capknown = cap;
    }
    BG.known[BG.nknown++] = e;
    BG.dirty = 1;
}

#define KNOWN_MAGIC 0x4B505052u /* "RPPK" */

static void known_load(void) {
    uint8_t *data = 0;
    size_t size = 0;
    uint32_t head[3];
    snprintf(BG.path, sizeof(BG.path), "%s/pipekeys.bin", plat_cache_dir());
    if (!read_file(BG.path, &data, &size)) return;
    if (size >= sizeof(head)) {
        memcpy(head, data, sizeof(head));
        if (head[0] == KNOWN_MAGIC && head[1] == (uint32_t)sizeof(KnownKey) && size >= sizeof(head) + (size_t)head[2] * sizeof(KnownKey)) {
            BG.known = malloc((size_t)(head[2] ? head[2] : 1) * sizeof(KnownKey));
            if (BG.known) {
                memcpy(BG.known, data + sizeof(head), (size_t)head[2] * sizeof(KnownKey));
                BG.nknown = BG.capknown = (int)head[2];
            }
        }
    }
    free(data);
}

static void known_save(void) {
    uint8_t *buf;
    uint32_t head[3];
    size_t size;
    if (!BG.dirty || !BG.path[0]) return;
    size = sizeof(head) + (size_t)BG.nknown * sizeof(KnownKey);
    buf = malloc(size);
    if (!buf) return;
    head[0] = KNOWN_MAGIC;
    head[1] = (uint32_t)sizeof(KnownKey);
    head[2] = (uint32_t)BG.nknown;
    memcpy(buf, head, sizeof(head));
    if (BG.nknown) memcpy(buf + sizeof(head), BG.known, (size_t)BG.nknown * sizeof(KnownKey));
    if (write_file(BG.path, buf, size)) BG.dirty = 0;
    free(buf);
}

static void bg_start(void) {
    int n = thread_core_count() - 1;
    known_load();
    if (!pc_setting_int("PipelinesAhead", 1)) return;
    if (thread_sema_create(&BG.sema, "rfpc_pipes", 0) != 0) return;
    if (thread_mutex_create(&BG.lock, "rfpc_pipes") != 0) {
        thread_sema_free(&BG.sema);
        return;
    }
    if (n > PIPE_THREADS_MAX) n = PIPE_THREADS_MAX;
    for (BG.nthreads = 0; BG.nthreads < (n > 1 ? n : 1); BG.nthreads++) {
        if (thread_create_prio(&BG.thread[BG.nthreads], "rfpc_pipes", bg_thread, 0, THREAD_CORE_ANY, 256 * 1024,
                               THREAD_PRIO_BACKGROUND) != 0)
            break;
    }
    if (!BG.nthreads) {
        thread_sema_free(&BG.sema);
        thread_mutex_free(&BG.lock);
        return;
    }
    BG.started = 1;
}

static void bg_stop(void) {
    int i;
    if (!BG.started) return;
    bg_quiesce();
    BG.quit = 1;
    for (i = 0; i < BG.nthreads; i++) thread_sema_post(&BG.sema);
    for (i = 0; i < BG.nthreads; i++) thread_join(&BG.thread[i]);
    thread_sema_free(&BG.sema);
    thread_mutex_free(&BG.lock);
    BG.started = 0;
    BG.nthreads = 0;
}

void vk_pipeline_stats(char *out, size_t cap) {
    snprintf(out, cap,
             "pipelines: %u made by the draws (%.1f ms on the main thread), %u made ahead in the background (%s), "
             "%u taken back, %u waited for (%.1f ms); %d keys known, kept on the disk %u time(s) during the run; %u "
             "given by the loads to %d thread(s), their ends waiting %.1f ms for them",
             BG.made_main, (double)BG.main_us / 1000.0, BG.made_ahead, BG.started ? "PipelinesAhead 1" : "off",
             BG.taken_back, BG.waited, (double)BG.wait_us / 1000.0, BG.nknown, BG.saves, BG.prepared, BG.nthreads,
             (double)BG.prep_wait_us / 1000.0);
}

/* The key's slot in the table, made (*fresh 1) when it has none; 0 without memory. */
static PipeSlot *slot_of(const VkPipeKey *k, int *fresh) {
    uint64_t h;
    unsigned i, mask;
    *fresh = 0;
    if (g_pipe_n * 2 >= g_pipe_cap) {
        /* grown: every pipeline placed again */
        unsigned cap = g_pipe_cap ? g_pipe_cap * 2 : 1024, j;
        PipeSlot *n = calloc(cap, sizeof(PipeSlot));
        if (!n) return 0;
        for (j = 0; j < g_pipe_cap; j++) {
            if (!g_pipes[j].used) continue;
            h = key_hash(&g_pipes[j].key);
            for (i = (unsigned)h & (cap - 1); n[i].used; i = (i + 1) & (cap - 1)) {
            }
            n[i] = g_pipes[j];
        }
        free(g_pipes);
        g_pipes = n;
        g_pipe_cap = cap;
    }
    mask = g_pipe_cap - 1;
    h = key_hash(k);
    for (i = (unsigned)h & mask; g_pipes[i].used; i = (i + 1) & mask) {
        if (memcmp(&g_pipes[i].key, k, sizeof(*k)) == 0) return &g_pipes[i];
    }
    memset(&g_pipes[i], 0, sizeof(g_pipes[i]));
    g_pipes[i].key = *k;
    g_pipes[i].used = 1;
    g_pipe_n++;
    *fresh = 1;
    return &g_pipes[i];
}

/* A pipeline a draw waited for, its time and its key, in the log (PipelineLog=1); how: "made by a draw" (none was
   being made), "taken back by a draw" (still in the threads' queue), "waited for by a draw" (a thread was making it). */
static void pipeline_log(const char *how, const VkPipeKey *k, uint64_t us) {
    GfxProg *p = !(k->prog & 0x8000) && k->prog >= 1 && k->prog <= g_nprogs ? g_progs[k->prog - 1] : 0;
    if (!pipeline_log_on()) return;
    pc_log("vulkan: pipeline %s in %.1f ms: program 0x%04x (signature %016llx, a mod's %d), depth %u, "
           "blend %u %u %u, samples %u, colour %u, %u arrays", how, (double)us / 1000.0, (unsigned)k->prog,
           p ? (unsigned long long)prog_sig(p) : 0ull, p ? p->mod : 0, k->depth, k->blend, k->src, k->dst, k->samples,
           k->fmt, k->nattr);
}

/* The last key a draw asked for and its pipeline: most draws ask for the one the draw before them did (let go of with
   the pipelines, prog_free_gpu). */
static VkPipeKey g_last_key;
static VkPipeline g_last_pipe;

VkPipeline vk_pipeline(const VkPipeKey *k) {
    PipeSlot *s;
    int fresh;
    if (!vk_live()) return 0;
    if (g_last_pipe && memcmp(k, &g_last_key, sizeof(*k)) == 0) return g_last_pipe;
    s = slot_of(k, &fresh);
    if (!s) return 0;
    if (fresh) {
        uint64_t t0 = thread_now_us();
        VkResult r = VK_SUCCESS;
        VkPipeline pipe = pipeline_create(k, &r);
        s->pipe = pipeline_made(k, pipe, r);
        BG.made_main++;
        BG.main_us += thread_now_us() - t0;
        BG.last_new_us = thread_now_us();
        pipeline_log("made by a draw", k, thread_now_us() - t0);
        known_add(k);
        return s->pipe;
    }
    if (s->job) {
        PipeJob *j = s->job;
        int mine = 0;
        uint64_t t0 = thread_now_us();
        thread_mutex_lock(&BG.lock);
        if (!j->taken) {
            /* still in the queue: taken back, made here now */
            PipeJob **pp = &BG.head, *prev = 0;
            while (*pp && *pp != j) prev = *pp, pp = &(*pp)->next;
            if (*pp) {
                *pp = j->next;
                if (BG.tail == j) BG.tail = prev;
            }
            j->taken = 1;
            mine = 1;
        }
        thread_mutex_unlock(&BG.lock);
        if (mine) {
            j->pipe = pipeline_create(&j->key, &j->res);
            BG.taken_back++;
            BG.main_us += thread_now_us() - t0;
            pipeline_log("taken back by a draw", k, thread_now_us() - t0);
        } else {
            if (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
                BG.waited++;
                while (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) thread_sleep_us(20);
                BG.wait_us += thread_now_us() - t0;
                pipeline_log("waited for by a draw", k, thread_now_us() - t0);
            }
            BG.made_ahead++;
        }
        s->pipe = pipeline_made(k, j->pipe, j->res);
        s->job = 0;
        free(j);
    }
    if (s->pipe) {
        g_last_key = *k;
        g_last_pipe = s->pipe;
    }
    return s->pipe;
}

/* At a frame's end: once no draw has made a pipeline for 2 s, the keys learnt since the last copy written to
   pipekeys.bin and the pipeline cache's copy asked of the background thread (pipelines.bin): a run ended without its
   shutdown (a crash, a session killed, a test copied away) keeps what it learnt for the next one, whose loads then make
   those pipelines ahead (docs/PORTING_PC.md "Every pipeline prepared at the load"). */
void vk_prog_frame_end(void) {
    if (!BG.dirty || thread_now_us() - BG.last_new_us < 2000000u) return;
    known_save();
    BG.saves++;
    if (!BG.started) {
        cache_save(0);
        return;
    }
    thread_mutex_lock(&BG.lock);
    BG.save_cache = 1;
    thread_mutex_unlock(&BG.lock);
    thread_sema_post(&BG.sema);
}

/* A key given to the background threads when it has no pipeline yet; 1 when queued. */
static int bg_queue(const VkPipeKey *k) {
    int fresh;
    PipeSlot *s = slot_of(k, &fresh);
    PipeJob *j;
    if (!s || !fresh) return 0;
    j = calloc(1, sizeof(*j));
    if (!j) {
        /* left to the draw that asks for it */
        s->used = 0;
        g_pipe_n--;
        return 0;
    }
    j->key = *k;
    s->job = j;
    thread_mutex_lock(&BG.lock);
    if (BG.tail) BG.tail->next = j;
    else BG.head = j;
    BG.tail = j;
    thread_mutex_unlock(&BG.lock);
    thread_sema_post(&BG.sema);
    return 1;
}

/* The pipelines known for a program (0: the basic program's variants) given to the background thread, at its making. */
void vk_pipeline_prewarm(GfxProg *p) {
    uint64_t sig;
    int i;
    if (!BG.started || !vk_live()) return;
    sig = p ? prog_sig(p) : 0;
    for (i = 0; i < BG.nknown; i++) {
        KnownKey *e = &BG.known[i];
        VkPipeKey k;
        if (e->sig != sig || (p ? (e->key.prog & 0x8000) != 0 : (e->key.prog & 0x8000) == 0)) continue;
        k = e->key;
        if (p) k.prog = (uint16_t)p->id;
        bg_queue(&k);
    }
}

int vk_pipeline_ahead_on(void) {
    return BG.started && vk_live();
}

void vk_pipeline_ahead(const VkPipeKey *k) {
    if (!BG.started || !vk_live()) return;
    if (bg_queue(k)) BG.prepared++;
}

void vk_pipeline_ahead_wait(void) {
    uint64_t t0;
    if (!BG.started) return;
    t0 = thread_now_us();
    for (;;) {
        int busy;
        thread_mutex_lock(&BG.lock);
        busy = BG.head != 0 || BG.inflight;
        thread_mutex_unlock(&BG.lock);
        if (!busy) break;
        thread_sleep_us(200);
    }
    BG.prep_waits++;
    BG.prep_wait_us += thread_now_us() - t0;
    if (BG.prepared != BG.prep_logged) {
        pc_log("vulkan: the load's pipelines ready: %u given by the loads so far (%d thread(s)), the last waited for "
               "%.1f ms", BG.prepared, BG.nthreads, (double)(thread_now_us() - t0) / 1000.0);
        BG.prep_logged = BG.prepared;
    }
}

/* ---- start and end ---- */

/* The pipeline cache's copy written to pipelines.bin; say: logged (the end's; the copies during the run, made by the
   background thread, are counted in the pipelines' line). */
static void cache_save(int say) {
    size_t size = 0;
    void *data;
    if (!g_cache || vkGetPipelineCacheData(VC.device, g_cache, &size, 0) != VK_SUCCESS || !size) return;
    data = malloc(size);
    if (data && vkGetPipelineCacheData(VC.device, g_cache, &size, data) == VK_SUCCESS &&
        write_file(g_cache_path, data, size) && say)
        pc_log("vulkan: pipeline cache kept (%u KiB, %u pipelines made this run)", (unsigned)(size / 1024),
               vk_stats.pipelines_made);
    free(data);
}

/* Test switch TestAllPrograms=1: every family game/shaders.c can describe (a superset: each output form with each
   lighting, the DX8 and DX7 variants, every bump frame, specular colour or map and each specular term, the omni lights,
   a combination of the list below, the alpha test) is written as GLSL and compiled, at start; the count and the
   failures go to the log. */
static void test_all_programs(void) {
    static const char *const combos[] = {"0", "s(0)", "0*1", "s(0+1)", "s(0+1+2)", "s(0+1)*2", "s(0*1+2+3)", "s(v*2+3)", "v", "w", "k", "m", "a",
                                         "u", "s(0+1+2)*3", "0*1*2*3"};
    int form, light, dx8, bump, spec, omni, n = 0, bad = 0, counter = 0;
    uint64_t t0 = thread_now_us();
    for (form = 0; form < SH_FORMS; form++) {
        int reads_e = form >= SH_C_LERPK && form != SH_BS && form != SH_SPEC_DA;
        for (light = 0; light < 3; light++) {
            for (dx8 = 0; dx8 < (light == 2 ? 2 : 1); dx8++) {
                for (bump = 0; bump < (light == 2 ? 4 : 1); bump++) {
                    for (spec = 0; spec < (light == 2 ? 4 : light == 1 ? 3 : 1); spec++) {
                        for (omni = 0; omni < 2; omni++) {
                            GfxProgDesc d;
                            GlslText vs = {0}, fs = {0};
                            VkShaderModule v, f;
                            int s;
                            char what[64];
                            {
                                /* Only what shaders.c can describe: the specular forms with a specular term, the
                                   reflection with the vertex normal or the world-frame bump, the tangent-frame bumps
                                   without reflection, the DX8 forms with DX8 and no world-frame bump. */
                                int needs_s = form == SH_SPEC || form == SH_SPEC_DA || (form >= SH_CS_LERPK && form <= SH_BS) ||
                                              (form >= SH_BCS_ADD_CA && form <= SH_BCS_ADDK) || form == SH_8CS_LERPK || form == SH_8CS_ADD ||
                                              form == SH_8CS_MAP;
                                int dx8_form = form >= SH_SPEC_DA;
                                if (light < 2 && form != SH_UNLIT && form != SH_NOV && form != SH_8C_LERPK && form != SH_8C_ADDK) continue;
                                if (light == 2 && (needs_s ? spec == 0 : spec != 0)) continue;
                                if (light == 2 && dx8_form && !dx8) continue;
                                if (light == 2 && dx8 && !dx8_form && form != SH_LIT && form != SH_SPEC && form != SH_UNLIT) continue;
                                if (dx8 && bump == 3) continue;
                                if (reads_e && (bump == 1 || bump == 2)) continue;
                                if (form == SH_BS ? (bump != 2 || spec < 2) : (bump == 2 && !dx8)) continue;
                                if (((form >= SH_BC_LERPK && form <= SH_BC_ADD_T1A) || (form >= SH_BCS_ADD_CA && form <= SH_BCS_ADDK)) && bump != 3) continue;
                                if (light == 2 && dx8 && spec == 3 && !(form == SH_8CS_MAP)) continue;
                            }
                            memset(&d, 0, sizeof(d));
                            d.f.light = (uint8_t)light;
                            d.f.form = (uint8_t)form;
                            str_copy(d.f.combo, sizeof(d.f.combo), combos[counter++ % (int)(sizeof(combos) / sizeof(combos[0]))]);
                            d.f.dx8 = (uint8_t)dx8;
                            d.f.bump = (uint8_t)bump;
                            d.f.cube = (uint8_t)reads_e;
                            d.f.vcube = (uint8_t)(reads_e && light == 1);
                            if (light == 2) {
                                d.f.spec = (uint8_t)(spec == 0 ? 0 : spec == 1 ? 1 : 2);
                                d.f.specsat = (uint8_t)(spec == 3 ? (dx8 ? 2 : 1) : 0);
                            } else if (light == 1) {
                                d.f.vspec = (uint8_t)(spec > 0);
                                d.f.spec = (uint8_t)(spec == 2 ? 2 : 0);
                                d.f.ambonly = (uint8_t)(spec == 0 && (counter & 1));
                            } else {
                                d.f.fogz = (uint8_t)(counter & 1);
                            }
                            if (form == SH_BS) {
                                d.f.lerp2 = (uint8_t)(counter & 1);
                                d.f.matalpha = (uint8_t)((counter >> 1) & 1);
                            }
                            if (omni && light == 2) {
                                d.f.omni = 1;
                                d.f.omni_sqrt = 1;
                                d.f.omni_half = (uint8_t)(d.f.spec != 0);
                                d.f.omni_spec = (uint8_t)(d.f.spec != 0);
                                d.f.omni_smooth = (uint8_t)(form == SH_BS);
                                d.f.omni_vcol = (uint8_t)(dx8 && (counter & 2));
                            } else if (omni && light == 1 && !d.f.ambonly) {
                                d.f.omni = 3;
                            }
                            d.test = (uint8_t)((counter >> 2) & 1);
                            for (s = 0; s < RS_COUNT; s++) d.uv[s] = -1;
                            d.uv[RS_T0] = 0;
                            d.uv[RS_T1] = 1;
                            d.uv[RS_T2] = 2;
                            d.uv[RS_T3] = 3;
                            if (d.f.spec == 2) d.uv[RS_SPEC] = 1;
                            if (bump) d.uv[RS_BUMP] = 2;
                            if (d.f.cube) d.uv[RS_CUBE] = 0;
                            d.uv_sets = 4;
                            d.tangents = (uint8_t)(bump != 0);
                            d.mod = -1;
                            vertex_glsl(&d, &vs);
                            fragment_glsl(&d, &fs);
                            snprintf(what, sizeof(what), "test %d (form %d light %d)", n, form, light);
                            v = f = 0;
                            if (!module_of(vs.p, 0, what, &v, 0, 0) || !module_of(fs.p, 1, what, &f, 0, 0) || !v || !f) bad++;
                            if (v) vkDestroyShaderModule(VC.device, v, 0);
                            if (f) vkDestroyShaderModule(VC.device, f, 0);
                            free(vs.p);
                            free(fs.p);
                            n++;
                        }
                    }
                }
            }
        }
    }
    pc_log("vulkan: TestAllPrograms: %d descriptions written as GLSL and compiled, %d failed, in %.1f s", n, bad,
           (double)(thread_now_us() - t0) / 1e6);
}

/* The pipeline layout of the generated programs and Vulkan's pipeline cache (from the last run's file). */
static int layout_and_cache(void) {
    VkPipelineLayoutCreateInfo li;
    VkPushConstantRange pr;
    VkDescriptorSetLayout set = vk_tex_set_layout();
    VkPipelineCacheCreateInfo pci;
    uint8_t *data = 0;
    size_t size = 0;
    memset(&pr, 0, sizeof(pr));
    pr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pr.size = sizeof(VkPush);
    memset(&li, 0, sizeof(li));
    li.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    li.setLayoutCount = 1;
    li.pSetLayouts = &set;
    li.pushConstantRangeCount = 1;
    li.pPushConstantRanges = &pr;
    if (vkCreatePipelineLayout(VC.device, &li, 0, &g_layout) != VK_SUCCESS) return 0;
    /* Vulkan's pipeline cache from the last run (the driver checks it is its own) */
    snprintf(g_cache_path, sizeof(g_cache_path), "%s/pipelines.bin", plat_cache_dir());
    make_dirs(plat_cache_dir());
    read_file(g_cache_path, &data, &size);
    memset(&pci, 0, sizeof(pci));
    pci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    pci.initialDataSize = data ? size : 0;
    pci.pInitialData = data;
    if (vkCreatePipelineCache(VC.device, &pci, 0, &g_cache) != VK_SUCCESS) {
        pci.initialDataSize = 0;
        pci.pInitialData = 0;
        vkCreatePipelineCache(VC.device, &pci, 0, &g_cache);
    }
    free(data);
    return 1;
}

int vk_prog_init(void) {
    int v;
    if (!layout_and_cache()) return 0;
    {
        GlslText fs = {0};
        basic_fragment_glsl(&fs);
        module_of(fs.p, 1, "basic program", &g_basic_fs, &g_basic_fs_code, &g_basic_fs_words);
        free(fs.p);
    }
    for (v = 0; v < VK_BASIC_VARIANTS; v++) {
        GlslText vs = {0};
        basic_vertex_glsl(v, &vs);
        module_of(vs.p, 0, "basic program", &g_basic_vs[v], &g_basic_vs_code[v], &g_basic_vs_words[v]);
        free(vs.p);
    }
    if (!g_basic_fs || !g_basic_vs[0]) {
        pc_log("vulkan: the basic program cannot be made (glslang.dll and run/cache/spirv): nothing could be drawn");
        return 0;
    }
    {
        /* the sun cascades' depth programs (a refusal: no sun shadow) */
        GlslText fs = {0};
        depth_fragment_glsl(&fs);
        module_of(fs.p, 1, "sun cascade depth", &g_depth_fs, &g_depth_fs_code, &g_depth_fs_words);
        free(fs.p);
        for (v = 0; v < VK_DEPTH_VARIANTS; v++) {
            GlslText vs = {0};
            depth_vertex_glsl(v, &vs);
            module_of(vs.p, 0, "sun cascade depth", &g_depth_vs[v], &g_depth_vs_code[v], &g_depth_vs_words[v]);
            free(vs.p);
        }
    }
    if (pc_setting_int("TestAllPrograms", 0)) test_all_programs();
    bg_start();
    vk_pipeline_prewarm(0);
    return 1;
}

/* Pipelines and modules let go of (the SPIR-V kept), then the cache and the layout. */
/* The probe of the sun shadows' reading (the "perf" lines: vk_frame_prepass.c probe_pass): a triangle over the screen
   whose pixels each read the sun's share as a lit program does (k_sun_funcs sun_term), at the point the depth prepass
   holds there (its depth through the view's projection inverted, SunP ip; its normal from the point's derivatives), the
   prepass's texture word in the push block's tex[0]; R8 out (what it writes is never shown: its time is the measure).
   Made at its first use, let go of with the programs. */
static VkShaderModule g_probe_vs, g_probe_fs;
static VkPipeline g_probe_pipe;
static int g_probe_failed;

/* A triangle over the screen through vs and fs into one R8 picture (the sun's probe, the ambient occlusion's passes):
   no depth, no blending, the viewport and scissors given at the draw. 0 when it cannot be made. */
static VkPipeline screen_pipeline(VkShaderModule vs, VkShaderModule fs) {
    VkPipeline pipe = 0;
    VkPipelineShaderStageCreateInfo st[2];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia;
    VkPipelineViewportStateCreateInfo vp;
    VkPipelineRasterizationStateCreateInfo rs;
    VkPipelineMultisampleStateCreateInfo ms;
    VkPipelineDepthStencilStateCreateInfo ds;
    VkPipelineColorBlendAttachmentState cba;
    VkPipelineColorBlendStateCreateInfo cb;
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy;
    VkPipelineRenderingCreateInfo ri;
    VkFormat color = VK_FORMAT_R8_UNORM;
    VkGraphicsPipelineCreateInfo ci;
    memset(st, 0, sizeof(st));
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vs;
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = fs;
    st[1].pName = "main";
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    memset(&ia, 0, sizeof(ia));
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    memset(&vp, 0, sizeof(vp));
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = vp.scissorCount = 1;
    memset(&rs, 0, sizeof(rs));
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    memset(&ms, 0, sizeof(ms));
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    memset(&ds, 0, sizeof(ds));
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    memset(&cba, 0, sizeof(cba));
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
    memset(&cb, 0, sizeof(cb));
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    memset(&dy, 0, sizeof(dy));
    dy.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachmentFormats = &color;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    ci.pNext = &ri;
    ci.stageCount = 2;
    ci.pStages = st;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dy;
    ci.layout = g_layout;
    if (vkCreateGraphicsPipelines(VC.device, g_cache, 1, &ci, 0, &pipe) != VK_SUCCESS) pipe = 0;
    return pipe;
}

/* The triangle over the screen's vertex program. */
static const char k_screen_vs[] = "#version 460\nvoid main() {\n vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
                                  " gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n}\n";

VkPipeline vk_probe_pipeline(void) {
    GlslText s;
    if (g_probe_pipe || g_probe_failed || !vk_live()) return g_probe_pipe;
    memset(&s, 0, sizeof(s));
    glsl_put(&s, "%s", k_screen_vs);
    if (!module_of(s.p, 0, "the sun's probe", &g_probe_vs, 0, 0)) g_probe_failed = 1;
    s.n = 0;
    glsl_prelude(&s, 1, 0);
    glsl_put(&s, "%s", k_sun_funcs);
    glsl_put(&s, "layout(location = 0) out vec4 outColor;\n"
            "void main() {\n"
            " SunP s = pc.fp.sh;\n"
            " uint t = pc.tex[0];\n"
            " vec2 sz = vec2(textureSize(sampler2D(T2D[TIX(t)], SMP[SIX(t)]), 0));\n"
            " float d = texelFetch(sampler2D(T2D[TIX(t)], SMP[SIX(t)]), ivec2(gl_FragCoord.xy), 0).r;\n"
            " vec4 c = s.ip * vec4(gl_FragCoord.x / sz.x * 2.0 - 1.0, 1.0 - gl_FragCoord.y / sz.y * 2.0, d * 2.0 - 1.0, 1.0);\n"
            " vec3 ng;\n"
            " float v = sun_term(c.xyz / c.w, ng);\n"
            " outColor = vec4(d < 1.0 ? v : 1.0);\n"
            "}\n");
    if (!g_probe_failed && !module_of(s.p, 1, "the sun's probe", &g_probe_fs, 0, 0)) g_probe_failed = 1;
    free(s.p);
    if (g_probe_failed) return 0;
    g_probe_pipe = screen_pipeline(g_probe_vs, g_probe_fs);
    if (!g_probe_pipe) g_probe_failed = 1;
    return g_probe_pipe;
}

/* ~Ambient Occlusion (game/port.h PORT_AMBIENT_OCCLUSION; docs/PORTING_PC.md "Ambient occlusion (port choice)"): the
   main view's, from its depth prepass (vk_frame_prepass.c ao_pass), in two triangles over the screen into R8 pictures.
   The push block: mv's columns (the view's frustum: left, right, bottom, top; its near and far planes, the radius in
   metres, the strength; its rectangle on the screen: x, y from the top, width, height; the farthest a pixel looks in
   pixels, the screen's width and height), tex[0] the prepass's depth, tex[1] the first pass's picture (the second's).
   - A pixel's point in eye space from its depth (OpenGL's frustum: the depth (ndc + 1) / 2) and its normal from the
     depths of its neighbours (on each axis the side nearer in depth: an edge's other side left out).
   - The first pass, after GTAO (Jimenez, Wu, Pesce, Jarabo 2016, "Practical Real-Time Strategies for Accurate Indirect
     Occlusion"): in 2 slices through the eye ray, the highest horizon on each side among 6 points of the depth up to
     the radius (nearer points denser), each point's weight falling to 0 at the radius (a far occluder does not count),
     the horizons held to the surface's own half space; the cosine-weighted visible arc of each slice in closed form,
     weighted by the normal's length in the slice, over what the open surface sees (1 when nothing hides the sky). The
     slices' angle and the points' offset change over every 4 x 4 pixels (the interleaved sampling of Bavoil and Jansen,
     2013, in one pass: 16 rotations): the 4 x 4 blur sums them.
   - The second pass: the mean over 4 x 4 pixels of the first's, each weighted by how near its point lies to the
     pixel's plane (2 % of the depth: an edge keeps its side), so the pattern goes and no halo crosses an edge.
   - ~Ambient Occlusion Half (mv[3].w, the divisor S: 2; 1 the screen's definition): the first pass runs over the
     screen's size divided by S, each of its pixels measuring at the screen's pixel S times its own (its top-left); the
     second, at every pixel of the screen, takes the 4 x 4 measures about its own place in the first's picture, each
     weighted by how near the point it was measured at lies to the pixel's plane: the blur is then the upsampling by
     the depths (the bilateral upsampling of half-definition occlusion: Bavoil and Sainz, "Image-Space Horizon-Based
     Ambient Occlusion", ShaderX7, 2009; McGuire, Mara and Luebke, "Scalable Ambient Obscurance", HPG 2012). With S 1
     both passes are the screen's, as before. */
static const char k_ao_common[] =
    "layout(location = 0) out vec4 outColor;\n"
    "float ao_depth(ivec2 q) {\n"
    " uint t = pc.tex[0];\n"
    " return texelFetch(sampler2D(T2D[TIX(t)], SMP[SIX(t)]), q, 0).r;\n"
    "}\n"
    "vec3 ao_eye(vec2 p, float d) {\n"
    " vec4 fr = pc.mv[0], nf = pc.mv[1], rc = pc.mv[2];\n"
    " float z = 2.0 * nf.x * nf.y / ((2.0 * d - 1.0) * (nf.y - nf.x) - (nf.y + nf.x));\n"
    " vec2 uv = vec2((p.x - rc.x) / rc.z, 1.0 - (p.y - rc.y) / rc.w);\n"
    " return vec3(mix(fr.x, fr.y, uv.x), mix(fr.z, fr.w, uv.y), -nf.x) * (z / -nf.x);\n"
    "}\n"
    "vec3 ao_at(ivec2 q) { return ao_eye(vec2(q) + 0.5, ao_depth(q)); }\n"
    "vec3 ao_normal(ivec2 q, vec3 P, ivec2 hi) {\n"
    " vec3 l = ao_at(max(q - ivec2(1, 0), ivec2(0))), r = ao_at(min(q + ivec2(1, 0), hi));\n"
    " vec3 u = ao_at(max(q - ivec2(0, 1), ivec2(0))), d = ao_at(min(q + ivec2(0, 1), hi));\n"
    " vec3 dx = abs(r.z - P.z) < abs(P.z - l.z) ? r - P : P - l;\n"
    " vec3 dy = abs(d.z - P.z) < abs(P.z - u.z) ? d - P : P - u;\n"
    " vec3 n = cross(dx, dy);\n"
    " float k = length(n);\n"
    " n = k > 1e-12 ? n / k : vec3(0.0, 0.0, 1.0);\n"
    " return dot(n, P) > 0.0 ? -n : n;\n"
    "}\n";

static const char k_ao_main[] =
    "const float AO_B[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);\n"
    "void main() {\n"
    " int S = max(int(pc.mv[3].w), 1);\n"
    " ivec2 q = ivec2(gl_FragCoord.xy) * S, hi = ivec2(pc.mv[3].yz) - 1;\n"
    " float d = ao_depth(q);\n"
    " vec3 P = ao_eye(vec2(q) + 0.5, d);\n"
    " float R = pc.mv[1].z;\n"
    " float rpx = min(R * pc.mv[2].w * pc.mv[1].x / ((pc.mv[0].w - pc.mv[0].z) * max(-P.z, 1e-3)), pc.mv[3].x);\n"
    " if (d >= 1.0 || rpx < 2.0) { outColor = vec4(1.0); return; }\n"
    " vec3 N = ao_normal(q, P, hi), V = normalize(-P);\n"
    " ivec2 cq = ivec2(gl_FragCoord.xy);\n"
    " int cell = (cq.x & 3) + 4 * (cq.y & 3);\n"
    " float rot = (AO_B[cell] + 0.5) / 16.0, jit = (AO_B[(cell * 7 + 5) & 15] + 0.5) / 16.0;\n"
    " float vis = 0.0, tot = 0.0, R2 = R * R;\n"
    " for (int i = 0; i < 2; i++) {\n"
    "  float phi = (float(i) + rot) * 1.5707963;\n"
    "  vec2 dir = vec2(cos(phi), sin(phi));\n"
    "  vec3 d3 = vec3(dir.x, -dir.y, 0.0);\n"
    "  vec3 ox = normalize(d3 - dot(d3, V) * V);\n"
    "  vec3 ax = cross(ox, V);\n"
    "  vec3 pn = N - ax * dot(N, ax);\n"
    "  float pl = length(pn);\n"
    "  if (pl < 1e-4) continue;\n"
    "  float n = sign(dot(pn, ox)) * acos(clamp(dot(pn, V) / pl, -1.0, 1.0));\n"
    "  float sn = sin(n), cn = cos(n), c2 = -sn, c1 = sn;\n"
    "  for (int j = 0; j < 6; j++) {\n"
    "   float t = (float(j) + jit) / 6.0;\n"
    "   vec2 o = dir * max(1.0, t * t * rpx);\n"
    "   for (int e = 0; e < 2; e++) {\n"
    "    ivec2 sq = ivec2(floor(vec2(q) + 0.5 + (e == 0 ? o : -o)));\n"
    "    if (any(lessThan(sq, ivec2(0))) || any(greaterThan(sq, hi))) continue;\n"
    "    vec3 v = ao_at(sq) - P;\n"
    "    float l2 = dot(v, v);\n"
    "    if (l2 < 1e-10) continue;\n"
    "    float c = dot(v, V) * inversesqrt(l2), w = clamp(1.0 - l2 / R2, 0.0, 1.0);\n"
    "    if (e == 0) c2 = max(c2, mix(-sn, c, w));\n"
    "    else c1 = max(c1, mix(sn, c, w));\n"
    "   }\n"
    "  }\n"
    "  float h2 = min(acos(clamp(c2, -1.0, 1.0)), n + 1.5707963), h1 = max(-acos(clamp(c1, -1.0, 1.0)), n - 1.5707963);\n"
    "  vis += pl * 0.25 * (-cos(2.0 * h1 - n) + cn + 2.0 * h1 * sn - cos(2.0 * h2 - n) + cn + 2.0 * h2 * sn);\n"
    "  tot += pl * (cn + n * sn);\n"
    " }\n"
    " float ao = tot > 1e-6 ? clamp(vis / tot, 0.0, 1.0) : 1.0;\n"
    " outColor = vec4(pow(ao, pc.mv[1].w));\n"
    "}\n";

static const char k_ao_blur[] =
    "void main() {\n"
    " ivec2 q = ivec2(gl_FragCoord.xy), hi = ivec2(pc.mv[3].yz) - 1;\n"
    " float d = ao_depth(q);\n"
    " if (d >= 1.0) { outColor = vec4(1.0); return; }\n"
    " vec3 P = ao_eye(vec2(q) + 0.5, d);\n"
    " vec3 N = ao_normal(q, P, hi);\n"
    " float tol = 1.0 / (0.02 * max(-P.z, 1e-3));\n"
    " uint t = pc.tex[1];\n"
    " int S = max(int(pc.mv[3].w), 1);\n"
    " ivec2 hq = q / S, hhi = (hi + S) / S - 1;\n"
    " float s = 0.0, ws = 0.0;\n"
    " for (int y = -2; y < 2; y++)\n"
    "  for (int x = -2; x < 2; x++) {\n"
    "   ivec2 sq = clamp(hq + ivec2(x, y), ivec2(0), hhi);\n"
    "   float w = max(0.0, 1.0 - abs(dot(ao_at(min(sq * S, hi)) - P, N)) * tol);\n"
    "   s += texelFetch(sampler2D(T2D[TIX(t)], SMP[SIX(t)]), sq, 0).r * w;\n"
    "   ws += w;\n"
    "  }\n"
    " outColor = vec4(ws > 0.0 ? s / ws : 1.0);\n"
    "}\n";

static VkShaderModule g_ao_vs, g_ao_fs[2];
static VkPipeline g_ao_pipe[2];
static int g_ao_failed;

VkPipeline vk_ao_pipeline(int k) {
    static const char *const what[2] = {"the ambient occlusion", "the ambient occlusion's blur"};
    GlslText s;
    if (k < 0 || k > 1) return 0;
    if (g_ao_pipe[k] || g_ao_failed || !vk_live()) return g_ao_pipe[k];
    memset(&s, 0, sizeof(s));
    if (!g_ao_vs) {
        glsl_put(&s, "%s", k_screen_vs);
        if (!module_of(s.p, 0, what[k], &g_ao_vs, 0, 0)) g_ao_failed = 1;
        s.n = 0;
    }
    glsl_prelude(&s, 1, 0);
    glsl_put(&s, "%s%s", k_ao_common, k ? k_ao_blur : k_ao_main);
    if (!g_ao_failed && !module_of(s.p, 1, what[k], &g_ao_fs[k], 0, 0)) g_ao_failed = 1;
    free(s.p);
    if (g_ao_failed) return 0;
    g_ao_pipe[k] = screen_pipeline(g_ao_vs, g_ao_fs[k]);
    if (!g_ao_pipe[k]) g_ao_failed = 1;
    return g_ao_pipe[k];
}

/* ~Rain Windscreen's programs (glass_vertex_glsl), made at the first glass drawn with its water; 0 when they cannot be
   (the glass then drawn without its water). Let go of with the programs (probe_free), made again at the next use. */
static int g_glass_failed;

int vk_glass_prog_ready(void) {
    GlslText s;
    if ((g_glass_vs && g_glass_fs) || g_glass_failed || !vk_live()) return g_glass_vs && g_glass_fs;
    memset(&s, 0, sizeof(s));
    glass_vertex_glsl(&s);
    if (!module_of(s.p, 0, "the glass's water", &g_glass_vs, 0, 0)) g_glass_failed = 1;
    s.n = 0;
    glass_fragment_glsl(&s);
    if (!g_glass_failed && !module_of(s.p, 1, "the glass's water", &g_glass_fs, 0, 0)) g_glass_failed = 1;
    free(s.p);
    return !g_glass_failed;
}

/* ~Rain Car Wetness's programs drawn over a draw whose program does not read the rain (rain_over_vertex_glsl), made at
   the first such draw of a car's part; 0 when they cannot be (the part then drawn dry, as before). Let go of with the
   programs (probe_free), made again at the next use. */
static int g_rover_failed;

int vk_rain_over_prog_ready(void) {
    GlslText s;
    if ((g_rover_vs && g_rover_fs) || g_rover_failed || !vk_live()) return g_rover_vs && g_rover_fs;
    memset(&s, 0, sizeof(s));
    rain_over_vertex_glsl(&s);
    if (!module_of(s.p, 0, "the rain over a part", &g_rover_vs, 0, 0)) g_rover_failed = 1;
    s.n = 0;
    rain_over_fragment_glsl(&s);
    if (!g_rover_failed && !module_of(s.p, 1, "the rain over a part", &g_rover_fs, 0, 0)) g_rover_failed = 1;
    free(s.p);
    return !g_rover_failed;
}

static void probe_free(void) {
    int k;
    if (VC.device) {
        if (g_probe_pipe) vkDestroyPipeline(VC.device, g_probe_pipe, 0);
        if (g_probe_vs) vkDestroyShaderModule(VC.device, g_probe_vs, 0);
        if (g_probe_fs) vkDestroyShaderModule(VC.device, g_probe_fs, 0);
        for (k = 0; k < 2; k++) {
            if (g_ao_pipe[k]) vkDestroyPipeline(VC.device, g_ao_pipe[k], 0);
            if (g_ao_fs[k]) vkDestroyShaderModule(VC.device, g_ao_fs[k], 0);
        }
        if (g_ao_vs) vkDestroyShaderModule(VC.device, g_ao_vs, 0);
        if (g_glass_vs) vkDestroyShaderModule(VC.device, g_glass_vs, 0);
        if (g_glass_fs) vkDestroyShaderModule(VC.device, g_glass_fs, 0);
        if (g_rover_vs) vkDestroyShaderModule(VC.device, g_rover_vs, 0);
        if (g_rover_fs) vkDestroyShaderModule(VC.device, g_rover_fs, 0);
    }
    g_glass_vs = g_glass_fs = 0;
    g_rover_vs = g_rover_fs = 0;
    g_probe_pipe = 0;
    g_probe_vs = g_probe_fs = 0;
    for (k = 0; k < 2; k++) {
        g_ao_pipe[k] = 0;
        g_ao_fs[k] = 0;
    }
    g_ao_vs = 0;
}

static void prog_free_gpu(void) {
    unsigned i;
    int v;
    bg_quiesce();
    probe_free();
    for (i = 0; i < g_pipe_cap; i++) {
        if (g_pipes[i].used && g_pipes[i].pipe && VC.device) vkDestroyPipeline(VC.device, g_pipes[i].pipe, 0);
        if (g_pipes[i].used && g_pipes[i].job) {
            if (g_pipes[i].job->done && g_pipes[i].job->pipe && VC.device) vkDestroyPipeline(VC.device, g_pipes[i].job->pipe, 0);
            free(g_pipes[i].job);
        }
    }
    free(g_pipes);
    g_pipes = 0;
    g_pipe_cap = g_pipe_n = 0;
    g_last_pipe = 0;
    for (i = 0; i < (unsigned)g_nprogs; i++) {
        GfxProg *p = g_progs[i];
        if (!p) continue;
        if (VC.device) {
            if (p->vs) vkDestroyShaderModule(VC.device, p->vs, 0);
            if (p->fs) vkDestroyShaderModule(VC.device, p->fs, 0);
            if (p->fs_hdr) vkDestroyShaderModule(VC.device, p->fs_hdr, 0);
        }
        p->vs = p->fs = p->fs_hdr = 0;
    }
    for (v = 0; v < VK_BASIC_VARIANTS; v++) {
        if (g_basic_vs[v] && VC.device) vkDestroyShaderModule(VC.device, g_basic_vs[v], 0);
        g_basic_vs[v] = 0;
    }
    if (g_basic_fs && VC.device) vkDestroyShaderModule(VC.device, g_basic_fs, 0);
    g_basic_fs = 0;
    for (v = 0; v < VK_DEPTH_VARIANTS; v++) {
        if (g_depth_vs[v] && VC.device) vkDestroyShaderModule(VC.device, g_depth_vs[v], 0);
        g_depth_vs[v] = 0;
    }
    if (g_depth_fs && VC.device) vkDestroyShaderModule(VC.device, g_depth_fs, 0);
    g_depth_fs = 0;
    if (g_cache && VC.device) vkDestroyPipelineCache(VC.device, g_cache, 0);
    g_cache = 0;
    if (g_layout && VC.device) vkDestroyPipelineLayout(VC.device, g_layout, 0);
    g_layout = 0;
}

void vk_prog_shutdown(void) {
    int i, v;
    bg_stop();
    known_save();
    cache_save(1);
    prog_free_gpu();
    for (i = 0; i < g_nprogs; i++) {
        if (!g_progs[i]) continue;
        free(g_progs[i]->vs_code);
        free(g_progs[i]->fs_code);
        free(g_progs[i]->fs_hdr_code);
        g_progs[i]->vs_code = g_progs[i]->fs_code = g_progs[i]->fs_hdr_code = 0;
    }
    for (v = 0; v < VK_BASIC_VARIANTS; v++) {
        free(g_basic_vs_code[v]);
        g_basic_vs_code[v] = 0;
    }
    free(g_basic_fs_code);
    g_basic_fs_code = 0;
    for (v = 0; v < VK_DEPTH_VARIANTS; v++) {
        free(g_depth_vs_code[v]);
        g_depth_vs_code[v] = 0;
    }
    free(g_depth_fs_code);
    g_depth_fs_code = 0;
}

void vk_prog_drop(void) {
    /* the cache of a lost device is not kept (its file stays the last run's) */
    prog_free_gpu();
}

int vk_prog_remake(void) {
    int i, v, failed = 0;
    if (!layout_and_cache()) return 0;
    g_basic_fs = g_basic_fs_code ? vk_shader_module(g_basic_fs_code, g_basic_fs_words) : 0;
    for (v = 0; v < VK_BASIC_VARIANTS; v++) g_basic_vs[v] = g_basic_vs_code[v] ? vk_shader_module(g_basic_vs_code[v], g_basic_vs_words[v]) : 0;
    if (!g_basic_fs || !g_basic_vs[0]) return 0;
    g_depth_fs = g_depth_fs_code ? vk_shader_module(g_depth_fs_code, g_depth_fs_words) : 0;
    for (v = 0; v < VK_DEPTH_VARIANTS; v++) g_depth_vs[v] = g_depth_vs_code[v] ? vk_shader_module(g_depth_vs_code[v], g_depth_vs_words[v]) : 0;
    for (i = 0; i < g_nprogs; i++) {
        GfxProg *p = g_progs[i];
        if (!p) continue;
        p->vs = p->vs_code ? vk_shader_module(p->vs_code, p->vs_words) : 0;
        p->fs = p->fs_code ? vk_shader_module(p->fs_code, p->fs_words) : 0;
        p->fs_hdr = p->fs_hdr_code ? vk_shader_module(p->fs_hdr_code, p->fs_hdr_words) : 0;
        if (!p->vs || !p->fs) failed++;
    }
    if (failed) pc_log("vulkan: %d programs not made again (their draws left out)", failed);
    /* the pipelines known, made again ahead as at the start */
    vk_pipeline_prewarm(0);
    for (i = 0; i < g_nprogs; i++) {
        if (g_progs[i]) vk_pipeline_prewarm(g_progs[i]);
    }
    return 1;
}

/* A program given back (game/gfx.h gfx_prog_free, vk_int.h). The thread that makes pipelines ahead is stopped first
   (its queue emptied, the pipeline it makes waited for: the slots of the other programs keep their jobs, which a draw
   then makes itself); the program's pipelines leave the table, which is filled again without them (open addressing),
   and go with its modules and memory to vk_mem.c's list: the frames recorded so far may still draw with them. */
void vk_prog_free(GfxProg *p) {
    PipeSlot *old = g_pipes;
    unsigned cap = g_pipe_cap, i;
    if (!p || p->id < 1 || p->id > g_nprogs || g_progs[p->id - 1] != p) return;
    bg_quiesce();
    if (old && cap) {
        PipeSlot *n = calloc(cap, sizeof(PipeSlot));
        unsigned kept = 0;
        if (n) {
            for (i = 0; i < cap; i++) {
                PipeSlot *s = &old[i];
                uint64_t h;
                unsigned j;
                if (!s->used) continue;
                if (s->key.depth != 2 && s->key.depth != 3 && !(s->key.prog & 0x8000) && s->key.prog == (uint16_t)p->id) {
                    vk_later_pipeline(s->pipe);
                    if (s->job) {
                        if (s->job->done) vk_later_pipeline(s->job->pipe);
                        free(s->job);
                    }
                    continue;
                }
                h = key_hash(&s->key);
                for (j = (unsigned)h & (cap - 1); n[j].used; j = (j + 1) & (cap - 1)) {
                }
                n[j] = *s;
                kept++;
            }
            free(old);
            g_pipes = n;
            g_pipe_n = kept;
        }
    }
    vk_later_module(p->vs);
    vk_later_module(p->fs);
    if (p->fs_hdr) vk_later_module(p->fs_hdr);
    free(p->vs_code);
    free(p->fs_code);
    free(p->fs_hdr_code);
    vk_later_memory(p->vregs);
    vk_later_memory(p->pregs);
    progs_lock();
    g_progs[p->id - 1] = 0;
    while (g_nprogs > 0 && !g_progs[g_nprogs - 1]) g_nprogs--;
    progs_unlock();
    vk_later_memory(p);
}
