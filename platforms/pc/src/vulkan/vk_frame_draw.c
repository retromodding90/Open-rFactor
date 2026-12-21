/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The draws: the interface's state as OpenGL kept it (faces, depth, blend), the vertex and index buffers, the basic
 * program's state and the programs' parameters, and each draw recorded with only what changed since the last one.
 */

#include "vk_frame_internal.h"

VkCmdState vk_cmd;

VkInterfaceState vk_state;

Buf *vk_buf_pieces[VK_BUF_PIECES];
int vk_buffer_count;
unsigned *vk_free_buffers;
int vk_free_buffer_count, vk_free_buffer_cap;
/* The handles taken and given back by the main thread and the models' load thread. */
static ThreadMutex g_buf_lock;
static int g_buf_lock_made;
Block *vk_blocks;
int vk_block_count, vk_block_cap;

/* The command buffer's state forgotten: each draw then sets everything again. */
void cmd_forget(void) {
    memset(&vk_cmd, 0, sizeof(vk_cmd));
    vk_cmd.cull = vk_cmd.front = vk_cmd.dtest = vk_cmd.dwrite = vk_cmd.dfunc = vk_cmd.bias_on = vk_cmd.bias = -1;
}

/* ---- states ---- */

void vkg_state(const GfxState *s) {
    vk_state.st = *s;
}
void vkg_blend(int on) {
    vk_state.st.blend = (uint8_t)(on != 0);
}
void vkg_blend_func(int src, int dst) {
    vk_state.st.src = (uint8_t)src;
    vk_state.st.dst = (uint8_t)dst;
}
void vkg_depth_test(int on) {
    vk_state.st.depth_test = (uint8_t)(on != 0);
}
void vkg_depth_write(int on) {
    vk_state.st.depth_write = (uint8_t)(on != 0);
}
void vkg_depth_func(int func) {
    vk_state.st.depth_func = (uint8_t)func;
}
void vkg_depth_far(int on) {
    vk_state.depth_far = on != 0;
}
void vkg_cull(int on) {
    vk_state.st.cull = (uint8_t)(on != 0);
}
void vkg_front_flip(int on) {
    /* a reflected copy (gfx.h gfx_front_flip): the other winding is front */
    vk_state.front_flip = on != 0;
}
void vkg_depth_bias(int bias) {
    vk_state.st.bias = (uint8_t)(bias > 0 ? (bias > 255 ? 255 : bias) : 0);
}

/* ---- buffers ---- */

static Buf *buf_of(unsigned id) {
    return id && (int)id <= __atomic_load_n(&vk_buffer_count, __ATOMIC_ACQUIRE) && vk_buf_at((int)id - 1)->used
               ? vk_buf_at((int)id - 1)
               : 0;
}

static void bufs_lock(void) {
    if (!g_buf_lock_made && thread_mutex_create(&g_buf_lock, "vk buffers") == 0) g_buf_lock_made = 1;
    /* (the load thread at the frames' priority while it holds the table: plat.h thread_hold_begin) */
    thread_hold_begin();
    if (g_buf_lock_made) thread_mutex_lock(&g_buf_lock);
}

static void bufs_unlock(void) {
    if (g_buf_lock_made) thread_mutex_unlock(&g_buf_lock);
    thread_hold_end();
}

/* A handle never given (its piece made at its first handle), 0 when none is left. Lock held. */
static unsigned buf_handle_new(void) {
    int k = vk_buffer_count, piece = k / VK_BUF_PIECE;
    if (piece >= VK_BUF_PIECES) return 0;
    if (!vk_buf_pieces[piece] && !(vk_buf_pieces[piece] = calloc(VK_BUF_PIECE, sizeof(Buf)))) return 0;
    __atomic_store_n(&vk_buffer_count, k + 1, __ATOMIC_RELEASE);
    return (unsigned)k + 1u;
}

unsigned vkg_buf_new(void) {
    unsigned id;
    bufs_lock();
    id = vk_free_buffer_count ? vk_free_buffers[--vk_free_buffer_count] : buf_handle_new();
    if (id) {
        memset(vk_buf_at((int)id - 1), 0, sizeof(Buf));
        vk_buf_at((int)id - 1)->used = 1;
    }
    bufs_unlock();
    return id;
}

/* A buffer's GPU storage: a new piece of the device's pages, filled from data (copied through staging) when there is
   some. 0 without the GPU memory. */
/* The copy of `bytes` from a staging buffer into a storage, recorded in the upload command buffer, the vertex input
   waiting for it. */
static void buf_copy_record(VkCommandBuffer cb, VkBuffer src, VkDeviceSize src_off, const VkAlloc *dst, size_t bytes) {
    VkBufferCopy c;
    VkMemoryBarrier2 mb;
    VkDependencyInfo di;
    c.srcOffset = src_off;
    c.dstOffset = dst->offset;
    c.size = bytes;
    vkCmdCopyBuffer(cb, src, dst->buffer, 1, &c);
    memset(&mb, 0, sizeof(mb));
    mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT;
    mb.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
    memset(&di, 0, sizeof(di));
    di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
    vk_stats.upload_bytes += bytes;
}

int buf_upload(Buf *b, size_t bytes, const void *data) {
    VkAlloc a;
    VkSpan st;
    VkCommandBuffer cb;
    if (!vk_mem_buffer(VK_POOL_DEVICE_BUF, bytes, &a)) return 0;
    b->a = a;
    if (data) {
        st = vk_staging(bytes);
        cb = st.map ? vk_cmd_upload() : 0;
        if (!cb) return 1; /* stored, its bytes not written (the device lost meanwhile: written when made again) */
        memcpy(st.map, data, bytes);
        buf_copy_record(cb, st.buffer, st.offset, &a, bytes);
    }
    return 1;
}

/* The models' load thread: the buffer's storage and a staging piece holding its bytes made there, so that the main
   thread only records their copy (buf_ahead_finish); nothing made without the memory (the main thread then makes the
   storage itself: buf_upload). */
static void buf_ahead(Buf *b, size_t bytes, const void *data) {
    VkAlloc dst, stage;
    memset(&stage, 0, sizeof(stage));
    /* (filled twice before the main thread's turn: the second fill takes the main thread's way) */
    if (!data || __atomic_load_n(&b->ahead, __ATOMIC_ACQUIRE) || !vk_load_device_enter()) return;
    if (vk_mem_buffer(VK_POOL_DEVICE_BUF, bytes, &dst)) {
        if (vk_mem_buffer(VK_POOL_STAGE, bytes, &stage) && stage.map) {
            memcpy(stage.map, data, bytes);
            b->ahead_a = dst;
            b->stage = stage;
            b->ahead = 1;
        } else {
            vk_mem_free_now(&stage);
            vk_mem_free_now(&dst);
        }
    }
    vk_load_device_leave();
}

/* A buffer made ahead: its storage taken, its copy recorded from its staging (given back once the frames that read it
   are done). The device lost meanwhile: its storage is made again with the others (device_remake). */
static void buf_ahead_finish(Buf *b, size_t bytes) {
    VkCommandBuffer cb = vk_live() ? vk_cmd_upload() : 0;
    b->a = b->ahead_a;
    if (cb) buf_copy_record(cb, b->stage.buffer, b->stage.offset, &b->a, bytes);
    vk_mem_free_later(&b->stage);
    memset(&b->ahead_a, 0, sizeof(b->ahead_a));
    memset(&b->stage, 0, sizeof(b->stage));
    __atomic_store_n(&b->ahead, 0, __ATOMIC_RELEASE);
}

void buf_ahead_drop(Buf *b) {
    vk_mem_free_now(&b->ahead_a);
    vk_mem_free_now(&b->stage);
    b->ahead = 0;
}

/* The models' load thread's gfx_buf_data: its bytes copied and given to the main thread, which makes the storage
   (vk_buf_load_finish); the draw state is left alone. */
static int buf_data_later(Buf *b, unsigned id, size_t bytes, const void *data, const char *what) {
    void *copy = 0;
    if (data && !(copy = malloc(bytes))) {
        pc_log("buffer %s: no memory for its copy, %u KiB not stored (not drawn)", what ? what : "?",
               (unsigned)((bytes + 1023) / 1024));
        return 0;
    }
    if (copy) memcpy(copy, data, bytes);
    b->pending = 1;
    b->stored = 1;
    b->cpu_bytes = bytes;
    buf_ahead(b, bytes, data);
    vk_load_buf(id, copy, bytes);
    glview_acct_add(2, id, bytes);
    return 1;
}

void vk_buf_load_finish(unsigned id, void *bytes, size_t n) {
    Buf *b = buf_of(id);
    if (!b) {
        free(bytes);
        return;
    }
    b->pending = 0;
    if (b->a.page) vk_mem_free_later(&b->a);
    memset(&b->a, 0, sizeof(b->a));
    free(b->cpu);
    b->cpu = 0;
    if (b->ahead) buf_ahead_finish(b, n);
    else if (vk_live() && !buf_upload(b, n, bytes)) {
        pc_log("buffer #%u of a model loaded on its thread: no GPU memory, %u KiB not stored (not drawn)", id,
               (unsigned)((n + 1023) / 1024));
        b->stored = 0;
    }
    /* its copy kept for a device made again, unless its owner keeps the bytes */
    if (b->nocopy) free(bytes);
    else b->cpu = bytes;
}

int vkg_buf_data(unsigned id, int kind, size_t bytes, const void *data, int dynamic, const char *what) {
    Buf *b = buf_of(id);
    (void)dynamic;
    if (vk_load_thread()) return b ? buf_data_later(b, id, bytes ? bytes : 4, data, what) : 0;
    /* As OpenGL's glBindBuffer then glBufferData: the buffer is bound for the next draws (vitaGL's way). */
    if (kind == GFX_INDICES) vk_state.ibuf = id;
    else vk_state.vbuf = id;
    if (!b) return 0;
    if (!bytes) bytes = 4;
    /* The CPU's copy first (a device made again after a loss fills the buffer from it), unless its owner keeps the
       bytes (gfx_buf_drop_copy). */
    if (data && !b->nocopy) {
        if (!b->cpu || b->cpu_bytes != bytes) {
            void *n = realloc(b->cpu, bytes);
            if (!n) {
                pc_log("buffer %s: no memory for its copy, %u KiB not stored (not drawn)", what ? what : "?",
                       (unsigned)((bytes + 1023) / 1024));
                return 0;
            }
            b->cpu = n;
        }
        memcpy(b->cpu, data, bytes);
    } else {
        free(b->cpu);
        b->cpu = 0;
    }
    b->cpu_bytes = bytes;
    /* New storage each time (the frames in flight may still read the old one: given back two frames later). */
    if (b->a.page || b->stored) {
        glview_acct_del(2, id);
        if (b->a.page) vk_mem_free_later(&b->a);
        memset(&b->a, 0, sizeof(b->a));
    }
    b->block = 0;
    b->stored = 1;
    if (vk_live() && !buf_upload(b, bytes, data)) {
        pc_log("buffer %s: no GPU memory, %u KiB not stored (not drawn)", what ? what : "?",
               (unsigned)((bytes + 1023) / 1024));
        b->stored = 0;
        free(b->cpu);
        b->cpu = 0;
        b->cpu_bytes = 0;
        return 0;
    }
    glview_acct_add(2, id, bytes);
    return 1;
}

void vkg_buf_free(unsigned *id) {
    Buf *b;
    if (!id || !*id) return;
    if (vk_load_thread()) {
        /* given back by the main thread, after what the load thread asked of it before */
        vk_load_buf_free(*id);
        *id = 0;
        return;
    }
    b = buf_of(*id);
    if (b) {
        glview_acct_del(2, *id);
        if (b->a.page) vk_mem_free_later(&b->a);
        free(b->cpu);
        memset(b, 0, sizeof(*b));
        bufs_lock();
        if (vk_free_buffer_count >= vk_free_buffer_cap) {
            int cap = vk_free_buffer_cap ? vk_free_buffer_cap * 2 : 1024;
            unsigned *n = realloc(vk_free_buffers, (size_t)cap * sizeof(unsigned));
            if (n) {
                vk_free_buffers = n;
                vk_free_buffer_cap = cap;
            }
        }
        if (vk_free_buffer_count < vk_free_buffer_cap) vk_free_buffers[vk_free_buffer_count++] = *id;
        bufs_unlock();
        if (vk_state.vbuf == *id) vk_state.vbuf = 0;
        if (vk_state.ibuf == *id) vk_state.ibuf = 0;
    }
    *id = 0;
}

/* The copy kept for a device made again, and its size (gfx.h). */
const void *vkg_buf_copy(unsigned id) {
    Buf *b = buf_of(id);
    return b ? b->cpu : 0;
}

size_t vkg_buf_copy_bytes(unsigned id) {
    Buf *b = buf_of(id);
    return b && b->cpu ? b->cpu_bytes : 0;
}

/* Its owner keeps the bytes from now on: the copy let go of, none kept by the next gfx_buf_data either; a device made
   again leaves the buffer empty (not drawn) until its owner fills it (device_remake). */
void vkg_buf_drop_copy(unsigned id) {
    Buf *b = buf_of(id);
    if (!b) return;
    if (vk_load_thread()) {
        /* its bytes are on their way to the main thread: let go of there (vk_buf_load_finish) */
        b->nocopy = 1;
        return;
    }
    free(b->cpu);
    b->cpu = 0;
    b->nocopy = 1;
}

const void *vkg_buf_peek(int kind, unsigned id) {
    /* The occlusion test's reference picture (Vita3K only) reads buffers back: the PC's live in the GPU's memory. The
       buffer is bound all the same, as glBindBuffer before the map. */
    if (id && kind == GFX_INDICES) vk_state.ibuf = id;
    else if (id) vk_state.vbuf = id;
    return 0;
}

static Block *block_find(const void *p) {
    int i;
    for (i = vk_block_count - 1; i >= 0; i--) {
        if (vk_blocks[i].ptr == p) return &vk_blocks[i];
    }
    return 0;
}

void *vkg_block_new(size_t bytes) {
    VkAlloc a;
    if (!vk_mem_buffer(VK_POOL_HOST_BUF, bytes, &a) || !a.map) return 0;
    if (vk_block_count >= vk_block_cap) {
        int cap = vk_block_cap ? vk_block_cap * 2 : 64;
        Block *n = realloc(vk_blocks, (size_t)cap * sizeof(Block));
        if (!n) {
            vk_mem_free_now(&a);
            return 0;
        }
        vk_blocks = n;
        vk_block_cap = cap;
    }
    memset(a.map, 0, bytes);
    vk_blocks[vk_block_count].ptr = a.map;
    vk_blocks[vk_block_count].a = a;
    vk_block_count++;
    return a.map;
}

void vkg_block_free(void *p) {
    Block *b;
    int i;
    if (!p) return;
    if (vk_load_thread()) {
        vk_load_block_free(p);
        return;
    }
    b = block_find(p);
    if (!b) return;
    vk_mem_free_later(&b->a);
    for (i = 0; i < vk_buffer_count; i++) {
        if (vk_buf_at(i)->used && vk_buf_at(i)->block == p) vk_buf_at(i)->block = 0;
    }
    *b = vk_blocks[--vk_block_count];
}

/* As OpenGL's glBindBuffer then the data: the buffer named is bound for the next draws (0: the one bound now). */
void vkg_buf_block(int kind, unsigned id, const void *block) {
    Buf *b;
    if (id && kind == GFX_INDICES) vk_state.ibuf = id;
    else if (id) vk_state.vbuf = id;
    if (!id) id = kind == GFX_INDICES ? vk_state.ibuf : vk_state.vbuf;
    b = buf_of(id);
    if (!b) return;
    if (b->a.page || b->stored) {
        glview_acct_del(2, id);
        if (b->a.page) vk_mem_free_later(&b->a);
        memset(&b->a, 0, sizeof(b->a));
    }
    free(b->cpu);
    b->cpu = 0;
    b->cpu_bytes = 0;
    b->stored = 0;
    b->block = block;
}

void vkg_bind_vertices(unsigned id) {
    /* (the draw state is the main thread's: nothing on the models' load thread) */
    if (!vk_load_thread()) vk_state.vbuf = id;
}

void vkg_bind_indices(unsigned id) {
    if (!vk_load_thread()) vk_state.ibuf = id;
}

/* A buffer's storage for a draw: its own, or the block it reads in place. */
int buf_storage(unsigned id, VkBuffer *buf, VkDeviceSize *off) {
    Buf *b = buf_of(id);
    if (!b) return 0;
    if (b->block) {
        Block *k = block_find(b->block);
        /* the page's buffer: made again with the device (the block's memory and address stay) */
        if (!k || !vk_alloc_buffer(&k->a)) return 0;
        *buf = vk_alloc_buffer(&k->a);
        *off = k->a.offset;
        return 1;
    }
    if (!b->a.page) return 0;
    *buf = b->a.buffer;
    *off = b->a.offset;
    return 1;
}

/* ---- the basic program's state ---- */

void vkg_basic_arrays_on(unsigned a) {
    vk_state.arrays |= a;
}
void vkg_basic_arrays_off(unsigned a) {
    vk_state.arrays &= ~a;
}
void vkg_basic_pointers(int stride, size_t pos, int pos_dims, long nrm, long uv) {
    vk_state.client = 0;
    vk_state.stride = stride;
    vk_state.pos_off = pos;
    vk_state.pos_dims = pos_dims;
    if (nrm >= 0) vk_state.nrm_off = nrm;
    if (uv >= 0) vk_state.uv_off = uv;
}
void vkg_basic_client(const float *xyz, const float *uv) {
    vk_state.client = 1;
    vk_state.cl_xyz = xyz;
    vk_state.cl_uv = uv;
    vk_state.pos_dims = 3;
}
void vkg_basic_texture(int on) {
    if (vk_state.tex_on != on) vk_state.bdirty = 1;
    vk_state.tex_on = on;
}
void vkg_basic_bind(unsigned tex) {
    vk_state.unit[0] = tex;
    vk_state.bias[0] = 0.0f;
    vk_state.addr[0] = 0;
}
void vkg_basic_bias(float bias) {
    vk_state.bias[0] = bias;
}
void vkg_basic_color(float r, float g, float b, float a) {
    vk_state.color[0] = r;
    vk_state.color[1] = g;
    vk_state.color[2] = b;
    vk_state.color[3] = a;
    vk_state.bdirty = 1;
}
void vkg_basic_alpha_test(int func, float ref) {
    vk_state.alpha_func = func == GFX_ALWAYS ? 0 : func;
    vk_state.alpha_ref = ref;
    vk_state.bdirty = 1;
}
void vkg_basic_lighting(int on) {
    vk_state.lighting = on;
    vk_state.bdirty = 1;
}
int vkg_basic_lit(void) {
    return vk_state.lighting;
}
void vkg_basic_light(const float dir[3], const float view[16]) {
    /* As OpenGL: the model-view becomes `view`, and the light's direction (towards it) is turned by it, normalised. */
    float v[3], l;
    if (view) memcpy(vk_state.mv, view, sizeof(vk_state.mv));
    v[0] = -(vk_state.mv[0] * dir[0] + vk_state.mv[4] * dir[1] + vk_state.mv[8] * dir[2]);
    v[1] = -(vk_state.mv[1] * dir[0] + vk_state.mv[5] * dir[1] + vk_state.mv[9] * dir[2]);
    v[2] = -(vk_state.mv[2] * dir[0] + vk_state.mv[6] * dir[1] + vk_state.mv[10] * dir[2]);
    l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0.0f) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
    memcpy(vk_state.light_eye, v, sizeof(v));
    vk_state.bdirty = 1;
}
void vkg_basic_fog(int mode, float start, float end, float density, const float color[3]) {
    vk_state.fog_mode = mode;
    vk_state.fog[0] = start;
    vk_state.fog[1] = end;
    vk_state.fog[2] = density;
    if (color) memcpy(vk_state.fog_col, color, sizeof(vk_state.fog_col));
    vk_state.bdirty = 1;
}
void vkg_basic_modelview(const float mv[16]) {
    memcpy(vk_state.mv, mv, sizeof(vk_state.mv));
}

/* The basic program's parameters in the frame's arena. */
static VkDeviceAddress basic_params(void) {
    if (vk_state.bdirty || vk_state.bepoch != vk_arena_epoch || !vk_state.baddr) {
        VkSpan sp = vk_arena(160, 16);
        float *p = (float *)sp.map;
        if (!p) return 0;
        memcpy(p, vk_state.proj, 64);
        memcpy(p + 16, vk_state.color, 16);
        p[20] = vk_state.light_eye[0];
        p[21] = vk_state.light_eye[1];
        p[22] = vk_state.light_eye[2];
        p[23] = vk_state.lighting ? 1.0f : 0.0f;
        p[24] = vk_state.ambient[0];
        p[25] = vk_state.ambient[1];
        p[26] = vk_state.ambient[2];
        p[27] = vk_state.tex_on ? 1.0f : 0.0f;
        p[28] = vk_state.light_col[0];
        p[29] = vk_state.light_col[1];
        p[30] = vk_state.light_col[2];
        p[31] = (float)vk_state.alpha_func;
        p[32] = vk_state.fog[0];
        p[33] = vk_state.fog[1];
        p[34] = vk_state.fog[2];
        p[35] = (float)vk_state.fog_mode;
        p[36] = vk_state.fog_col[0];
        p[37] = vk_state.fog_col[1];
        p[38] = vk_state.fog_col[2];
        p[39] = vk_state.alpha_ref;
        vk_state.baddr = sp.addr;
        vk_state.bepoch = vk_arena_epoch;
        vk_state.bdirty = 0;
    }
    return vk_state.baddr;
}

/* ---- programs' state ---- */

void vkg_prog_use(GfxProg *p) {
    if (!vk_load_thread()) vk_state.prog = p;
}

void vkg_prog_frame(GfxProg *p, const GfxFrameParams *f) {
    /* (a mod's program takes it too, under ~Rain Car Wetness: the view's frame of the rain drawn over its draws, vk_rain_over;
       its own shader reads its registers) */
    if (!p) return;
    memcpy(p->fp, f->proj, 64);
    memcpy(p->fp + 16, f->fog, 16);
    memcpy(p->fp + 20, f->sun, 16);
    memcpy(p->fp + 24, f->fog_color, 16);
    memcpy(p->fp + 28, f->w, 48);
    p->fp_set = 1;
    p->fp_epoch = 0;
}

void vkg_prog_material(GfxProg *p, const GfxMatParams *m) {
    if (!p || p->mod) return;
    memcpy(p->mp, m->amb, 16);
    memcpy(p->mp + 4, m->dif, 16);
    memcpy(p->mp + 8, m->spc, 16);
    memcpy(p->mp + 12, m->tint, 16);
    p->mp[16] = m->kk;
    p->mp[17] = m->ref;
    p->mp[18] = m->kz;
    /* a car's draw (~Rain Car Shelter: MatP.kr.w 1), else a road of the track (~Wet Track Look: 2) */
    p->mp[19] = m->car > 0.5f ? m->car : m->road > 0.5f ? 2.0f : 0.0f;
    if (p->key.f.omni) {
        /* the object's omni lights (gfx.h GfxMatParams.op, oc, on) */
        memcpy(p->mp + 20, m->op, sizeof(m->op));
        memcpy(p->mp + 44, m->oc, sizeof(m->oc));
        p->mp[68] = m->on;
        p->mp[69] = p->mp[70] = p->mp[71] = 0.0f;
    }
    /* the scene ambient's part (~Directional Light, MatP la: after the omni lights, else in op[0]'s place) */
    memcpy(p->mp + (p->key.f.omni ? 72 : 20), m->la, 16);
    /* a track's material that moves (game/track_motion.h): its rows after la's place with omni lights (MatP mo) */
    if (p->key.f.motion && m->mo) memcpy(p->mp + VK_MOTION_AT, m->mo, GFX_MOTION_ROWS * 4 * sizeof(float));
    p->mp_set = 1;
    p->mp_epoch = 0;
}

/* The headlights' projection (gfx.h GfxProjParams): its block in place of the material's (k: alpha, reference, a car's
   receiver); the beam as a light's (GfxProgFeat.proj 2) after it: the first lamp, the car's up and forward axes, a
   lamp's light, the receiver's diffuse, the second lamp. */
void vkg_prog_projector(GfxProg *p, const GfxProjParams *pp) {
    if (!p || p->mod) return;
    memcpy(p->mp, pp->tex, 64);
    memcpy(p->mp + 16, pp->dir, 16);
    p->mp[20] = pp->alpha;
    p->mp[21] = pp->ref;
    p->mp[22] = pp->car;
    p->mp[23] = 0.0f;
    memcpy(p->mp + 24, pp->lamp, 16);
    memcpy(p->mp + 28, pp->up, 16);
    memcpy(p->mp + 32, pp->fwd, 16);
    memcpy(p->mp + 36, pp->col, 16);
    memcpy(p->mp + 40, pp->dif, 16);
    memcpy(p->mp + 44, pp->lamp2, 16);
    /* the beam as a light's gloss: the receiver's specular colour and power, its specular map's uv pair (k.w) */
    memcpy(p->mp + 48, pp->spc, 16);
    p->mp[23] = pp->spec_uv;
    p->mp_set = 1;
    p->mp_epoch = 0;
}

/* A shadow's projection (gfx.h GfxShadowParams): its block in place of the material's. */
void vkg_prog_shadow(GfxProg *p, const GfxShadowParams *sp) {
    if (!p || p->mod) return;
    memcpy(p->mp, sp->tex, 64);
    memcpy(p->mp + 16, sp->amb, 64);
    memcpy(p->mp + 32, sp->rect, 16);
    memcpy(p->mp + 36, sp->k, 16);
    memcpy(p->mp + 40, sp->dir, 16);
    memcpy(p->mp + 44, sp->centre, 16);
    p->mp_set = 1;
    p->mp_epoch = 0;
}

/* The dynamic sky (gfx.h GfxSkyParams): its rows in place of the material's block. */
void vkg_prog_sky(GfxProg *p, const GfxSkyParams *sp) {
    if (!p || p->mod) return;
    memcpy(p->mp, sp->v, sizeof(sp->v));
    p->mp_set = 1;
    p->mp_epoch = 0;
}

void vkg_prog_modelview(GfxProg *p, const float mv[16]) {
    if (p) memcpy(p->mv, mv, sizeof(p->mv));
}

static void reg_store(GfxProg *p, int pixel, int reg, const float *v, int regs) {
    float *dst = pixel ? p->pregs : p->vregs;
    int n = pixel ? p->npregs : p->nvregs;
    if (!dst || reg < 0 || reg >= n || regs <= 0) return;
    if (reg + regs > n) regs = n - reg;
    if (memcmp(dst + reg * 4, v, (size_t)regs * 16) == 0) return;
    memcpy(dst + reg * 4, v, (size_t)regs * 16);
    if (pixel) p->pdirty = 1;
    else p->vdirty = 1;
}

void vkg_prog_reg(GfxProg *p, int pixel, int reg, const float *v, int regs) {
    float vp[16];
    int i;
    if (!p || !p->mod || reg < 0 || regs <= 0) return;
    if (!pixel && reg == 0 && regs >= 4) {
        /* c0-c3, view x projection by rows: OpenGL's clip depth (-w..w) made Direct3D's, which is Vulkan's (0..w);
           the depth a shader writes from it is then Direct3D's too */
        memcpy(vp, v, sizeof(vp));
        for (i = 0; i < 4; i++) vp[8 + i] = 0.5f * v[8 + i] + 0.5f * v[12 + i];
        reg_store(p, 0, 0, vp, 4);
        if (regs > 4) reg_store(p, 0, 4, v + 16, regs - 4);
        return;
    }
    if (pixel && (reg == HLSL_PS_FOG || reg == HLSL_PS_TEST)) {
        /* the port's own registers (Direct3D's fixed fog and alpha test, hlsl.h), where the mod's text placed them */
        reg = p->port_reg[reg == HLSL_PS_TEST];
        if (reg < 0) return;
    }
    reg_store(p, pixel, reg, v, regs);
}

void vkg_prog_maps(const int *unit, const unsigned *tex, const float *bias, const uint8_t *addr, int n) {
    int i;
    for (i = 0; i < n; i++) {
        if (unit[i] >= 0 && unit[i] < 8) {
            vk_state.unit[unit[i]] = tex[i];
            vk_state.bias[unit[i]] = bias ? bias[i] : 0.0f;
            vk_state.addr[unit[i]] = addr ? addr[i] : 0;
        }
    }
}

unsigned vkg_prog_default_map(int which) {
    return vk_tex_default(which);
}

void vkg_prog_arrays(GfxProg *p, const GfxLayout *l) {
    if (!p) return;
    p->layout = *l;
    p->layout_set = 1;
}

/* A program with skin (the animated pit crew): its palette for the next draws, copied into the frame's arena now
   (each draw of a man takes its own); the vertex program reads it by its address (VkPush.p2). */
void vkg_prog_bones(GfxProg *p, const float *rows, int n) {
    VkSpan sp;
    if (!p || p->mod || !p->key.skin || !rows || n <= 0) return;
    if (n > GFX_SKIN_BONES) n = GFX_SKIN_BONES;
    sp = vk_arena((VkDeviceSize)n * 48u, 16);
    if (!sp.map) {
        p->bones_addr = 0;
        return;
    }
    memcpy(sp.map, rows, (size_t)n * 48u);
    p->bones_addr = sp.addr;
    p->bones_epoch = vk_arena_epoch;
}

void vkg_prog_unbind(int was_used) {
    (void)was_used;
    vk_state.prog = 0;
    memset(vk_state.unit, 0, sizeof(vk_state.unit));
    memset(vk_state.bias, 0, sizeof(vk_state.bias));
    memset(vk_state.addr, 0, sizeof(vk_state.addr));
}

/* ---- draws ---- */

/* A texture handle as the word a draw pushes: its place, its sampler (with the level bias of the stage it is read
   for, spec_materiaux_textures 5, and the addressing of its GFX block's SamplerState, addr: gfx.h). cube: the unit
   reads a cube map. */
static uint32_t tex_word_addr(unsigned tex, int cube, float bias, unsigned addr) {
    int i = vk_tex_index(tex);
    if (i < 0 || vk_tex[i].cube != cube) {
        i = vk_tex_index(cube ? vk_tex_black_cube() : vk_tex_default(GFX_MAP_WHITE));
        if (i < 0) return 0;
    }
    if (vk_tex[i].cube) return VK_TEX_WORD(i, vk_tex_sampler_addr(14, bias, addr));
    return VK_TEX_WORD(i, vk_tex_sampler_addr(VK_SAMPLER(vk_tex[i].repeat, vk_tex[i].mode), bias, addr));
}

uint32_t tex_word(unsigned tex, int cube, float bias) {
    return tex_word_addr(tex, cube, bias, 0);
}

static VkCompareOp cmp_op(int f) {
    static const VkCompareOp k[8] = {VK_COMPARE_OP_NEVER, VK_COMPARE_OP_LESS, VK_COMPARE_OP_EQUAL, VK_COMPARE_OP_LESS_OR_EQUAL,
                                     VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NOT_EQUAL, VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS};
    return k[(unsigned)f & 7u];
}

static void set_dynamic(void) {
    float r[4];
    VkViewport vp;
    VkRect2D sc;
    int has_depth = vk_targets[vk_frame.cur].depth != 0;
    int dtest = has_depth && vk_state.st.depth_test, dwrite = has_depth && vk_state.st.depth_test && vk_state.st.depth_write;
    int front = (vk_frame.cur == 0 ? vk_state.front_ccw : !vk_state.front_ccw) ^ vk_state.front_flip;
    map_rect(vk_state.vp[0], vk_state.vp[1], vk_state.vp[2], vk_state.vp[3], r);
    vp.x = r[0];
    vp.width = r[2];
    if (vk_frame.cur == 0) {
        /* the screen: OpenGL's y upwards (a negative height) */
        vp.y = r[1] + r[3];
        vp.height = -r[3];
    } else {
        vp.y = r[1];
        vp.height = r[3];
    }
    /* gfx_depth_far: every fragment at the far plane (its range a point), tested as the draw's state says */
    vp.minDepth = vk_state.depth_far ? 1.0f : 0.0f;
    vp.maxDepth = 1.0f;
    if (vp.width < 1.0f) vp.width = 1.0f;
    if (vp.height == 0.0f) vp.height = 1.0f;
    if (!vk_cmd.vp_set || memcmp(&vp, &vk_cmd.vp, sizeof(vp)) != 0) {
        rc_cmd(RC_VP, &vp, sizeof(vp));
        vk_cmd.vp = vp;
        vk_cmd.vp_set = 1;
    }
    sc = scissor_rect();
    if (!vk_cmd.sc_set || memcmp(&sc, &vk_cmd.sc, sizeof(sc)) != 0) {
        rc_cmd(RC_SC, &sc, sizeof(sc));
        vk_cmd.sc = sc;
        vk_cmd.sc_set = 1;
    }
    if (vk_cmd.cull != vk_state.st.cull) {
        int v = vk_state.st.cull != 0;
        rc_cmd(RC_CULL, &v, sizeof(v));
        vk_cmd.cull = vk_state.st.cull;
    }
    if (vk_cmd.front != front) {
        int v = front != 0;
        rc_cmd(RC_FRONT, &v, sizeof(v));
        vk_cmd.front = front;
    }
    if (vk_cmd.dtest != dtest) {
        rc_cmd(RC_DTEST, &dtest, sizeof(dtest));
        vk_cmd.dtest = dtest;
    }
    if (vk_cmd.dwrite != dwrite) {
        rc_cmd(RC_DWRITE, &dwrite, sizeof(dwrite));
        vk_cmd.dwrite = dwrite;
    }
    if (vk_cmd.dfunc != vk_state.st.depth_func) {
        int v = (int)cmp_op(vk_state.st.depth_func);
        rc_cmd(RC_DFUNC, &v, sizeof(v));
        vk_cmd.dfunc = vk_state.st.depth_func;
    }
    if (vk_cmd.bias_on != (vk_state.st.bias > 0)) {
        int v = vk_state.st.bias > 0;
        rc_cmd(RC_BIASON, &v, sizeof(v));
        vk_cmd.bias_on = vk_state.st.bias > 0;
    }
    if (vk_state.st.bias > 0 && vk_cmd.bias != vk_state.st.bias) {
        /* glPolygonOffset(-bias, -bias): towards the eye */
        float v = -(float)vk_state.st.bias;
        rc_cmd(RC_BIAS, &v, sizeof(v));
        vk_cmd.bias = vk_state.st.bias;
    }
}

void push_block(const VkPush *pc) {
    RcPush q;
    q.layout = vk_prog_layout();
    q.pc = *pc;
    rc_cmd(RC_PUSH, &q, sizeof(q));
}

void bind_vertices(VkBuffer buf, VkDeviceSize off, VkDeviceSize stride) {
    if (vk_cmd.vb != buf || vk_cmd.vb_off != off || vk_cmd.vb_stride != stride) {
        RcBuf b;
        b.buf = buf, b.off = off, b.stride = stride;
        rc_cmd(RC_VB, &b, sizeof(b));
        vk_cmd.vb = buf;
        vk_cmd.vb_off = off;
        vk_cmd.vb_stride = stride;
    }
}

static void bind_indices(VkBuffer buf, VkDeviceSize off) {
    if (vk_cmd.ib != buf || vk_cmd.ib_off != off) {
        RcBuf b;
        b.buf = buf, b.off = off, b.stride = 0;
        rc_cmd(RC_IB, &b, sizeof(b));
        vk_cmd.ib = buf;
        vk_cmd.ib_off = off;
    }
}

/* The pipeline of a draw bound, and the bindless table with it (a mod's draw binds its own set 0 instead). 0 when the
   pipeline cannot be made: the draw is left out. */
int bind_pipeline(const VkPipeKey *key, VkPipelineLayout layout) {
    VkPipeline pipe = vk_pipeline(key);
    if (!pipe) return 0;
    if (vk_cmd.pipe != pipe) {
        rc_cmd(RC_PIPE, &pipe, sizeof(pipe));
        vk_cmd.pipe = pipe;
        vk_stats.pipeline_binds++;
    }
    if (vk_cmd.layout != layout) {
        vk_cmd.layout = layout;
        vk_cmd.set_bound = 0;
        vk_cmd.mod_set = 0;
    }
    if (!vk_cmd.set_bound && layout == vk_prog_layout()) {
        RcSet s;
        memset(&s, 0, sizeof(s));
        s.layout = layout;
        s.set = vk_tex_set();
        rc_cmd(RC_SET, &s, sizeof(s));
        vk_cmd.set_bound = 1;
    }
    return 1;
}

static void key_init(VkPipeKey *k, int prog) {
    memset(k, 0, sizeof(*k));
    k->prog = (uint16_t)prog;
    k->blend = vk_state.st.blend;
    k->src = vk_state.st.blend ? vk_state.st.src : 0;
    k->dst = vk_state.st.blend ? vk_state.st.dst : 0;
    k->depth = vk_targets[vk_frame.cur].depth != 0;
    k->samples = (uint8_t)(vk_targets[vk_frame.cur].samples > 1 ? vk_targets[vk_frame.cur].samples : 1);
    k->fmt = (uint8_t)vk_targets[vk_frame.cur].fmt;
}

void key_attr(VkPipeKey *k, int loc, int fmt, size_t off) {
    VkAttr *a = &k->attr[k->nattr++];
    a->loc = (uint8_t)loc;
    a->fmt = (uint8_t)fmt;
    a->off = (uint16_t)(off > 4095 ? 4095 : off);
}

/* A game's program's vertex in a key, from a layout: the attributes its vertex shader reads (their offsets from the
   layout's first array). */
static void prog_attrs(GfxProg *p, const GfxLayout *l, VkPipeKey *k) {
    size_t base = l->off[0];
    int a;
    unsigned want = 0;
    if (p->mod) {
        for (a = 0; a < 9; a++) {
            if (p->vs_loc[a] >= 0) want |= 1u << a;
        }
        /* inputs the port has no array for: the position's bytes */
        for (a = 0; a < p->n_extra; a++) key_attr(k, p->vs_extra[a], VK_FMT_F3, 0);
    } else {
        want = 7u;
        for (a = 0; a < p->key.uv_sets && a < 4; a++) want |= 1u << (3 + a);
        if (p->key.tangents) want |= (1u << 7) | (1u << 8);
        /* a program with skin: the joints and their weights (locations 9 and 10, 4 bytes read normalized) */
        if (p->key.skin) want |= (1u << 9) | (1u << 10);
    }
    for (a = 0; a < GFX_LAYOUT_ARRAYS; a++) {
        int fmt, loc;
        size_t rel;
        if (!(want & (1u << a))) continue;
        loc = p->mod ? p->vs_loc[a] : a;
        if (a == 2 || a >= 9) fmt = VK_FMT_UNORM4;
        else if (a == 1 || a >= 7) fmt = l->packed ? VK_FMT_SNORM4 : VK_FMT_F3;
        else if (a == 0) fmt = VK_FMT_F3;
        else fmt = VK_FMT_F2;
        /* an array the mesh lacks reads the position's bytes (the program does not use it) */
        rel = (l->present & (1u << a)) && l->off[a] >= base ? l->off[a] - base : 0;
        if ((l->present & (1u << a)) == 0) fmt = a == 2 || a >= 9 ? VK_FMT_UNORM4 : a == 0 || a == 1 || a >= 7 ? VK_FMT_F3 : VK_FMT_F2;
        key_attr(k, loc, fmt, rel);
    }
}

/* The vertex of a game's program from its layout, from the bound buffer. */
static int prog_vertices(GfxProg *p, VkPipeKey *k, VkBuffer *buf, VkDeviceSize *off, VkDeviceSize *stride) {
    const GfxLayout *l = &p->layout;
    if (!p->layout_set || !buf_storage(vk_state.vbuf, buf, off)) return 0;
    *off += l->off[0];
    *stride = (VkDeviceSize)l->stride;
    prog_attrs(p, l, k);
    return 1;
}

/* The pictures the world is drawn into, as key_init sees them while it is drawn: the screen's (its samples, the
   world's HDR picture with ~Tone Mapping) and a view of the world's target (the rear view, the wet look's view: one
   sample, its alpha kept); the pipelines of each made by the threads (vk_prog.c vk_pipeline_ahead). The key k holds
   all but its samples and colour. */
void prepare_in_pictures(VkPipeKey *k) {
    int i, tone = vk_tone_on();
    for (i = 0; i < 2; i++) {
        k->samples = (uint8_t)(i == 0 && VC.samples > 1 ? VC.samples : 1);
        k->fmt = (uint8_t)(!tone ? VK_COLOR_LDR : i == 0 ? VK_COLOR_HDR : VK_COLOR_HDR_ALPHA);
        vk_pipeline_ahead(k);
    }
}

int vkg_prog_prepare(GfxProg *p, const GfxLayout *l, int blend, int src, int dst) {
    VkPipeKey k;
    if (!vk_pipeline_ahead_on()) return 0;
    if (!p || !l) return 1;
    if (vk_load_thread()) {
        /* the pipelines' table is the main thread's: prepared there (vk_load.c) */
        vk_load_prepare(p, l, blend, src, dst, 0, 0);
        return 1;
    }
    memset(&k, 0, sizeof(k));
    k.prog = (uint16_t)p->id;
    k.blend = (uint8_t)(blend != 0);
    k.src = (uint8_t)(blend ? src : 0);
    k.dst = (uint8_t)(blend ? dst : 0);
    k.depth = 1;
    prog_attrs(p, l, &k);
    prepare_in_pictures(&k);
    rain_over_prepare(p, l, blend, dst);
    return 1;
}

/* A target's pipeline of a program (gfx_prog_prepare_target): one sample, its depth and its colour as
   vkg_target_create makes them from the flags. */
int vkg_prog_prepare_target(GfxProg *p, const GfxLayout *l, int blend, int src, int dst, int flags) {
    VkPipeKey k;
    if (!vk_pipeline_ahead_on()) return 0;
    if (!p || !l) return 1;
    if (vk_load_thread()) {
        vk_load_prepare(p, l, blend, src, dst, 1, flags);
        return 1;
    }
    memset(&k, 0, sizeof(k));
    k.prog = (uint16_t)p->id;
    k.blend = (uint8_t)(blend != 0);
    k.src = (uint8_t)(blend ? src : 0);
    k.dst = (uint8_t)(blend ? dst : 0);
    k.depth = (uint8_t)((flags & GFX_TARGET_DEPTH) != 0);
    k.samples = 1;
    k.fmt = (uint8_t)((flags & GFX_TARGET_WORLD) && vk_tone_on() ? VK_COLOR_HDR_ALPHA : VK_COLOR_LDR);
    prog_attrs(p, l, &k);
    vk_pipeline_ahead(&k);
    return 1;
}

/* A load's end: the windscreen's water prepared with the load's own pipelines (vk_frame_rain.c glass_over_prepare),
   then the wait for every key given. */
void vkg_prog_prepared_wait(void) {
    glass_over_prepare();
    vk_pipeline_ahead_wait();
}

/* The basic program's vertex: a pipeline variant and its attributes, from the bound buffer or client memory (count:
   the vertices the draw reaches). */
int basic_vertices(VkPipeKey *k, int count, VkBuffer *buf, VkDeviceSize *off, VkDeviceSize *stride) {
    int variant = 0;
    if (vk_state.arrays & GFX_ARR_NRM) variant |= VK_BASIC_NRM;
    if (vk_state.arrays & GFX_ARR_UV) variant |= VK_BASIC_UV;
    if (!(vk_state.arrays & GFX_ARR_POS)) return 0;
    if (vk_state.client || !vk_state.vbuf) {
        /* client memory (the shadow and headlight quads): position and uv copied into the frame's arena */
        VkSpan sp;
        int v;
        if (!vk_state.client || !vk_state.cl_xyz || count <= 0) return 0;
        sp = vk_arena((VkDeviceSize)count * 20u, 16);
        if (!sp.map) return 0;
        for (v = 0; v < count; v++) {
            float *d = (float *)(sp.map + (size_t)v * 20);
            d[0] = vk_state.cl_xyz[v * 3];
            d[1] = vk_state.cl_xyz[v * 3 + 1];
            d[2] = vk_state.cl_xyz[v * 3 + 2];
            d[3] = vk_state.cl_uv && (vk_state.arrays & GFX_ARR_UV) ? vk_state.cl_uv[v * 2] : 0.0f;
            d[4] = vk_state.cl_uv && (vk_state.arrays & GFX_ARR_UV) ? vk_state.cl_uv[v * 2 + 1] : 0.0f;
        }
        variant &= ~VK_BASIC_NRM;
        key_init(k, 0x8000 | variant);
        key_attr(k, 0, VK_FMT_F3, 0);
        if (variant & VK_BASIC_UV) key_attr(k, 3, VK_FMT_F2, 12);
        *buf = sp.buffer;
        *off = sp.offset;
        *stride = 20;
        return 1;
    } else {
        size_t base = vk_state.pos_off;
        if (!buf_storage(vk_state.vbuf, buf, off)) return 0;
        if ((variant & VK_BASIC_NRM) && (size_t)vk_state.nrm_off < base) base = (size_t)vk_state.nrm_off;
        if ((variant & VK_BASIC_UV) && (size_t)vk_state.uv_off < base) base = (size_t)vk_state.uv_off;
        key_init(k, 0x8000 | variant);
        key_attr(k, 0, vk_state.pos_dims == 2 ? VK_FMT_F2 : VK_FMT_F3, vk_state.pos_off - base);
        if (variant & VK_BASIC_NRM) key_attr(k, 1, VK_FMT_F3, (size_t)vk_state.nrm_off - base);
        if (variant & VK_BASIC_UV) key_attr(k, 3, VK_FMT_F2, (size_t)vk_state.uv_off - base);
        *off += base;
        *stride = (VkDeviceSize)vk_state.stride;
        return 1;
    }
}

/* A program's frame block for this frame's arena (the sun shadows' block it points to: sh), made once a frame. */
static VkDeviceAddress prog_frame_block(GfxProg *p, VkDeviceAddress sh) {
    if (p->fp_epoch != vk_arena_epoch || p->fp_sun != sh) {
        VkSpan sp = vk_arena(176, 16);
        if (!sp.map) return 0;
        memcpy(sp.map, p->fp, 160);
        memcpy(sp.map + 160, &sh, 8);
        memset(sp.map + 168, 0, 8);
        p->fp_addr = sp.addr;
        p->fp_epoch = vk_arena_epoch;
        p->fp_sun = sh;
    }
    return p->fp_addr;
}

/* Everything a draw needs, recorded; 0 when it cannot be drawn. vcount: vertices reached (client draws). */
static int draw_prepare(int vcount) {
    VkPipeKey key;
    VkBuffer vb = 0;
    VkDeviceSize voff = 0, vstride = 0;
    VkPush pc;
    GfxProg *p = vk_state.prog;
    int u;
    vk_glass_over.on = 0;
    vk_rain_over.on = 0;
    /* a sun cascade's pass: its depth only */
    if (vk_sun.pass) return sun_draw_prepare(vcount);
    rendering_begin();
    if (!vk_frame.rendering) return 0;
    memset(&pc, 0, sizeof(pc));
    if (p) {
        key_init(&key, p->id);
        if (!prog_vertices(p, &key, &vb, &voff, &vstride)) return 0;
        if (p->mod) {
            VkDescriptorSet set;
            if (!bind_pipeline(&key, vk_hlsl_layout())) return 0;
            set = vk_hlsl_set(p, vk_state.unit, vk_state.bias, vk_state.addr);
            if (!set) return 0;
            bind_vertices(vb, voff, vstride);
            set_dynamic();
            /* never into the depth prepass (its own programs), but it may stop it */
            if (vk_prepass.armed) pre_draw(p, &key, 0);
            checkpoint(CK_MOD, key.prog, p, 0, 0);
            if (vk_rain_car.d && vk_rain_car.dmap && p->fp_set) {
                /* a car's part: the rain over it (vk_rain_over) and, on the active car's glass, the windscreen's water (vk_glass_over), each
                   with the view's frame block (its position at the vertex's start: the layout's first array) */
                VkDeviceAddress fp = prog_frame_block(p, sun_block());
                rain_over_arm(&key, p, p->mv, fp);
                glass_over_mod_arm(&key, p->mv, fp);
            }
            return 1;
        }
        if (!p->fp_set || !p->mp_set) return 0;
        {
            /* the frame's block, and the sun shadows' block it points to (the view's: game/gfx.h gfx_sun_shadow_set; its
               copy with the depth prepass's word when the draw may leave a covered fragment's cascades unread) */
            int skip = pre_skip_ok();
            VkDeviceAddress sh = skip ? vk_prepass.addr : sun_block();
            if (skip) vk_prepass.used = 1;
            /* ~Ambient Occlusion: the screen pass's draws read its picture */
            if (vk_ambient_occlusion.armed && vk_prepass.armed && vk_record.defer) sh = ao_block(sh);
            if (vk_prepass.armed) {
                vk_prepass.all_draws++;
                vk_prepass.skips_draws += (unsigned)skip;
            }
            if (!prog_frame_block(p, sh)) return 0;
        }
        if (p->mp_epoch != vk_arena_epoch) {
            size_t mbytes = p->key.f.sky ? sizeof(((GfxSkyParams *)0)->v) : p->key.f.shadow ? 192
                            : p->key.f.proj == 2 ? 208 : p->key.f.proj ? 96
                            : p->key.f.motion ? VK_MOTION_BYTES : p->key.f.omni ? 304 : 96;
            VkSpan sp = vk_arena(mbytes, 16);
            if (!sp.map) return 0;
            memcpy(sp.map, p->mp, mbytes);
            p->mp_addr = sp.addr;
            p->mp_epoch = vk_arena_epoch;
        }
        memcpy(pc.mv, p->mv, sizeof(pc.mv));
        pc.p0 = p->fp_addr;
        pc.p1 = p->mp_addr;
        if (p->key.skin) {
            /* the palette given for this draw (gfx_prog_bones), in this frame's arena */
            if (!p->bones_addr || p->bones_epoch != vk_arena_epoch) return 0;
            pc.p2 = p->bones_addr;
        } else if (vk_rain_car.d && vk_rain_car.epoch == vk_arena_epoch) {
            /* ~Rain Car Wetness: a car's part (vkg_rain_part) */
            pc.p2 = vk_rain_car.d;
        }
        for (u = 0; u < 8; u++) pc.tex[u] = tex_word_addr(vk_state.unit[u], u == p->cube_unit, vk_state.bias[u],
                                                          vk_state.addr[u]);
        vk_glass_over.fp = pc.p0;
        vk_glass_over.fp_epoch = vk_arena_epoch;
        vk_glass_over.fp_cur = vk_frame.cur;
    } else {
        if (!basic_vertices(&key, vcount, &vb, &voff, &vstride)) return 0;
        memcpy(pc.mv, vk_state.mv, sizeof(pc.mv));
        pc.p0 = basic_params();
        if (!pc.p0) return 0;
        pc.tex[0] = tex_word(vk_state.tex_on ? vk_state.unit[0] : 0, 0, vk_state.tex_on ? vk_state.bias[0] : 0.0f);
    }
    if (!bind_pipeline(&key, vk_prog_layout())) return 0;
    bind_vertices(vb, voff, vstride);
    set_dynamic();
    push_block(&pc);
    if (vk_prepass.armed) pre_draw(p, &key, &pc);
    checkpoint(CK_DRAW, key.prog, p, &pc, 0);
    /* ~Rain Windscreen: a glass of the active car, its water drawn after it (glass_over_draw) */
    if (vk_rain_car.d && vk_rain_car.dmap) {
        int glass_block_now = vk_glass_over.fp_epoch == vk_arena_epoch && vk_glass_over.fp_cur == vk_frame.cur;
        glass_over_arm(&key, pc.mv, p ? pc.p0 : glass_block_now ? vk_glass_over.fp : 0);
    }
    /* ~Rain Car Wetness: a car's part whose program of the port's does not read it, the rain drawn over it (vk_rain_over) */
    if (p && vk_rain_car.d && vk_rain_car.dmap && vk_prog_reads_rain(&p->key) == 2) rain_over_arm(&key, p, pc.mv, pc.p0);
    return 1;
}

/* Bytes a buffer holds (its own storage, or its block). */
static VkDeviceSize buf_bytes(unsigned id) {
    Buf *b = buf_of(id);
    Block *k;
    if (!b) return 0;
    if (!b->block) return b->a.size;
    k = block_find(b->block);
    return k ? k->a.size : 0;
}

unsigned vk_index_past;

void vkg_draw_indexed(int first, int count) {
    VkBuffer ib;
    VkDeviceSize ioff, have;
    if (count <= 0 || first < 0 || !buf_storage(vk_state.ibuf, &ib, &ioff)) return;
    if (!vk_state.prog && (vk_state.client || !vk_state.vbuf)) return; /* client vertices need client indices */
    /* Indices past the buffer's end: the GPU would read whatever follows in its page (the buffers are pieces of
       large pages) and fetch vertices at those values, possibly outside any memory (a fault: the driver resets the
       program's work). Never seen; written to the log and left out (a port's safety, the case being a fault). */
    have = buf_bytes(vk_state.ibuf);
    if ((VkDeviceSize)((uint64_t)first + (uint64_t)count) * 2u > have) {
        if (vk_index_past++ < 16u)
            pc_log("vulkan: a draw reads indices %d to %d of a buffer of %u indices (buffer %u): left out", first,
                   first + count - 1, (unsigned)(have / 2u), vk_state.ibuf);
        return;
    }
    if (!draw_prepare(0)) return;
    bind_indices(ib, ioff);
    {
        RcDraw d;
        d.count = (uint32_t)count, d.first = (uint32_t)first;
        rc_cmd(RC_DRAWI, &d, sizeof(d));
        rain_over_draw(RC_DRAWI, &d);
        glass_over_draw(RC_DRAWI, &d);
    }
    vk_stats.draws++;
}

void vkg_draw_indexed_client(const uint16_t *idx, int count) {
    int i, top = 0;
    VkSpan sp;
    if (count <= 0 || !idx) return;
    for (i = 0; i < count; i++) {
        if (idx[i] > top) top = idx[i];
    }
    if (!draw_prepare(top + 1)) return;
    sp = vk_arena((VkDeviceSize)count * 2u, 16);
    if (!sp.map) return;
    memcpy(sp.map, idx, (size_t)count * 2u);
    bind_indices(sp.buffer, sp.offset);
    {
        RcDraw d;
        d.count = (uint32_t)count, d.first = 0;
        rc_cmd(RC_DRAWI, &d, sizeof(d));
        rain_over_draw(RC_DRAWI, &d);
        glass_over_draw(RC_DRAWI, &d);
    }
    vk_stats.draws++;
}

void vkg_draw_2d(unsigned tex, const Gfx2DVert *v, int count) {
    VkPipeKey key;
    VkSpan sp;
    VkPush pc;
    GfxProg *was = vk_state.prog;
    if (count <= 0 || !v) return;
    /* As OpenGL: the vertex buffer unbound, position, uv and colour arrays from client memory, the map on unit 0 and
       texturing on; the arrays are switched off after. */
    vk_state.vbuf = 0;
    vk_state.unit[0] = tex;
    if (!vk_state.tex_on) vk_state.bdirty = 1;
    vk_state.tex_on = 1;
    vk_state.prog = 0;
    rendering_begin();
    if (!vk_frame.rendering) {
        vk_state.prog = was;
        return;
    }
    sp = vk_arena((VkDeviceSize)count * sizeof(Gfx2DVert), 16);
    if (!sp.map) {
        vk_state.prog = was;
        return;
    }
    memcpy(sp.map, v, (size_t)count * sizeof(Gfx2DVert));
    key_init(&key, 0x8000 | VK_BASIC_UV | VK_BASIC_COL);
    key_attr(&key, 0, VK_FMT_F2, 0);
    key_attr(&key, 3, VK_FMT_F2, 8);
    key_attr(&key, 2, VK_FMT_UNORM4, 16);
    memset(&pc, 0, sizeof(pc));
    memcpy(pc.mv, vk_state.mv, sizeof(pc.mv));
    pc.p0 = basic_params();
    pc.tex[0] = tex_word(tex, 0, 0.0f);
    vk_state.prog = was;
    if (!pc.p0) return;
    if (!bind_pipeline(&key, vk_prog_layout())) return;
    bind_vertices(sp.buffer, sp.offset, sizeof(Gfx2DVert));
    set_dynamic();
    push_block(&pc);
    checkpoint(CK_2D, key.prog, 0, &pc, 0);
    {
        RcDraw d;
        d.count = (uint32_t)count, d.first = 0;
        rc_cmd(RC_DRAW, &d, sizeof(d));
    }
    vk_stats.draws++;
    vk_state.arrays &= ~(unsigned)(GFX_ARR_POS | GFX_ARR_UV | GFX_ARR_COL);
}

/* Draws of a mod's program, its descriptor set bound (vk_hlsl.c calls this once its set is made). */
void vk_frame_bind_mod_set(VkDescriptorSet set, const uint32_t *offsets, uint32_t n) {
    RcSet s;
    memset(&s, 0, sizeof(s));
    s.layout = vk_hlsl_layout();
    s.set = set;
    s.set1 = vk_tex_set();
    s.n = n > 4 ? 4 : n;
    if (s.n) memcpy(s.offs, offsets, s.n * sizeof(uint32_t));
    rc_cmd(RC_SET, &s, sizeof(s));
    /* set 0 now holds the mod's set: the next draw of a generated program binds the bindless table again */
    vk_cmd.layout = vk_hlsl_layout();
    vk_cmd.set_bound = 0;
    vk_cmd.mod_set = set;
    vk_stats.sets++;
}
