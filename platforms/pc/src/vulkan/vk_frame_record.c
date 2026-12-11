/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * A pass's commands kept in a list and recorded by several threads (RecordThreads, docs/PORTING_PC.md §32): the
 * list's commands, its pieces recorded into secondary command buffers by the workers, then executed in their order
 * at the pass's end, so that every draw is given exactly what one thread would have given it.
 */

#include "vk_frame_internal.h"

/* ---- a pass's commands recorded by several threads (docs/PORTING_PC.md §32) ----
   With RecordThreads (rfpc.ini; -1 by default, the useful count), a pass's commands are kept in a list on the main
   thread, already resolved (the pipelines made, the parameter blocks written to the frame's arena, the descriptor sets
   made: everything the draw functions do, the same way), and cut every RecordChunk draws; each piece is recorded by a
   worker into a secondary command buffer of its own pool (one per thread and frame slot) while the main thread goes on
   with the pass, each piece first setting again the state the pass had where it starts (a secondary inherits none).
   The pass's last piece is recorded by the main thread itself. At the pass's end the primary begins the pass for
   secondaries and executes them in their order: every draw is given the same state, pipeline, buffers, push and
   parameters as the one thread gave it, in the same order: the same picture. A pass of one piece is played by the main
   thread into the primary. Nothing of a piece is shared but read: the pieces' buffers, the pipelines and sets. */

VkRecord vk_record;

void rc_state_reset(RcState *s) {
    memset(s, 0, sizeof(*s));
    s->cull = s->front = s->dtest = s->dwrite = s->dfunc = s->bias_on = -1;
}

/* One command on a command buffer. */
static void rc_emit(VkCommandBuffer cb, int type, const void *p) {
    switch (type) {
    case RC_PIPE: vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, *(const VkPipeline *)p); break;
    case RC_SET: {
        const RcSet *s = p;
        VkDescriptorSet two[2];
        two[0] = s->set;
        two[1] = s->set1;
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s->layout, 0, s->set1 ? 2 : 1, two, s->n,
                                s->n ? s->offs : 0);
        break;
    }
    case RC_VP: vkCmdSetViewport(cb, 0, 1, (const VkViewport *)p); break;
    case RC_SC: vkCmdSetScissor(cb, 0, 1, (const VkRect2D *)p); break;
    case RC_CULL: vkCmdSetCullMode(cb, *(const int *)p ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE); break;
    case RC_FRONT: vkCmdSetFrontFace(cb, *(const int *)p ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE); break;
    case RC_DTEST: vkCmdSetDepthTestEnable(cb, (VkBool32)*(const int *)p); break;
    case RC_DWRITE: vkCmdSetDepthWriteEnable(cb, (VkBool32)*(const int *)p); break;
    case RC_DFUNC: vkCmdSetDepthCompareOp(cb, (VkCompareOp)*(const int *)p); break;
    case RC_BIASON: vkCmdSetDepthBiasEnable(cb, (VkBool32)*(const int *)p); break;
    case RC_BIAS: vkCmdSetDepthBias(cb, *(const float *)p, 0.0f, *(const float *)p); break;
    case RC_VB: {
        const RcBuf *b = p;
        vkCmdBindVertexBuffers2(cb, 0, 1, &b->buf, &b->off, 0, &b->stride);
        break;
    }
    case RC_IB: {
        const RcBuf *b = p;
        vkCmdBindIndexBuffer(cb, b->buf, b->off, VK_INDEX_TYPE_UINT16);
        break;
    }
    case RC_PUSH: {
        const RcPush *q = p;
        vkCmdPushConstants(cb, q->layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(q->pc),
                           &q->pc);
        break;
    }
    case RC_DRAW: vkCmdDraw(cb, ((const RcDraw *)p)->count, 1, ((const RcDraw *)p)->first, 0); break;
    case RC_DRAWI: vkCmdDrawIndexed(cb, ((const RcDraw *)p)->count, 1, ((const RcDraw *)p)->first, 0, 0); break;
    case RC_CHECK: vk_cmd_checkpoint(cb, (const void *)(uintptr_t)*(const uint64_t *)p); break;
    case RC_TS: vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp,
                                     *(const uint32_t *)p); break;
    case RC_CLEAR: {
        const RcClear *c = p;
        vkCmdClearAttachments(cb, c->n, c->a, 1, &c->r);
        break;
    }
    default: break;
    }
}

static void rc_track(RcState *s, int type, const void *p) {
    switch (type) {
    case RC_PIPE: s->pipe = *(const VkPipeline *)p; break;
    case RC_SET: s->set = *(const RcSet *)p; break;
    case RC_VP: s->vp = *(const VkViewport *)p, s->vp_set = 1; break;
    case RC_SC: s->sc = *(const VkRect2D *)p, s->sc_set = 1; break;
    case RC_CULL: s->cull = *(const int *)p; break;
    case RC_FRONT: s->front = *(const int *)p; break;
    case RC_DTEST: s->dtest = *(const int *)p; break;
    case RC_DWRITE: s->dwrite = *(const int *)p; break;
    case RC_DFUNC: s->dfunc = *(const int *)p; break;
    case RC_BIASON: s->bias_on = *(const int *)p; break;
    case RC_BIAS: s->bias = *(const float *)p, s->bias_set = 1; break;
    case RC_VB: s->vb = *(const RcBuf *)p; break;
    case RC_IB: s->ib = *(const RcBuf *)p; break;
    default: break;
    }
}

/* The state where a piece starts, set again on its command buffer. */
void rc_prologue(VkCommandBuffer cb, const RcState *s) {
    if (s->pipe) rc_emit(cb, RC_PIPE, &s->pipe);
    if (s->set.set) rc_emit(cb, RC_SET, &s->set);
    if (s->vp_set) rc_emit(cb, RC_VP, &s->vp);
    if (s->sc_set) rc_emit(cb, RC_SC, &s->sc);
    if (s->cull >= 0) rc_emit(cb, RC_CULL, &s->cull);
    if (s->front >= 0) rc_emit(cb, RC_FRONT, &s->front);
    if (s->dtest >= 0) rc_emit(cb, RC_DTEST, &s->dtest);
    if (s->dwrite >= 0) rc_emit(cb, RC_DWRITE, &s->dwrite);
    if (s->dfunc >= 0) rc_emit(cb, RC_DFUNC, &s->dfunc);
    if (s->bias_on >= 0) rc_emit(cb, RC_BIASON, &s->bias_on);
    if (s->bias_set) rc_emit(cb, RC_BIAS, &s->bias);
    if (s->vb.buf) rc_emit(cb, RC_VB, &s->vb);
    if (s->ib.buf) rc_emit(cb, RC_IB, &s->ib);
}

void rc_play(VkCommandBuffer cb, const uint8_t *b, size_t n) {
    size_t at = 0;
    while (at < n) {
        uint32_t type, size;
        memcpy(&type, b + at, 4);
        memcpy(&size, b + at + 4, 4);
        rc_emit(cb, (int)type, b + at + 8);
        at += 8u + size;
    }
}

/* A secondary command buffer of a thread's pool for a piece of the pass, begun inside it. */
static VkCommandBuffer rc_secondary(ThreadCtx *t, const RcChunk *c) {
    VkCommandBufferInheritanceRenderingInfo ir;
    VkCommandBufferInheritanceInfo ii;
    VkCommandBufferBeginInfo bi;
    VkFormat color = vk_color_format(c->fmt);
    VkCommandBuffer cb;
    if (t->usedsec >= t->nsec) {
        VkCommandBufferAllocateInfo ai;
        if (t->nsec >= RC_SEC_MAX) return 0;
        memset(&ai, 0, sizeof(ai));
        ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        ai.commandPool = t->pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(VC.device, &ai, &t->sec[t->nsec]) != VK_SUCCESS) return 0;
        t->nsec++;
    }
    cb = t->sec[t->usedsec++];
    memset(&ir, 0, sizeof(ir));
    ir.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO;
    ir.colorAttachmentCount = 1;
    ir.pColorAttachmentFormats = &color;
    ir.depthAttachmentFormat = c->depth ? VC.depth_format : VK_FORMAT_UNDEFINED;
    ir.stencilAttachmentFormat = c->stencil ? VC.depth_format : VK_FORMAT_UNDEFINED;
    ir.rasterizationSamples = c->samples > 1 ? (VkSampleCountFlagBits)c->samples : VK_SAMPLE_COUNT_1_BIT;
    memset(&ii, 0, sizeof(ii));
    ii.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
    ii.pNext = &ir;
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT | VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
    bi.pInheritanceInfo = &ii;
    if (vkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) return 0;
    return cb;
}

/* A worker (lane 1..) or the main thread (lane 0) records a piece. */
static void rc_record(void *arg, int item, int lane) {
    RcChunk *c = arg;
    (void)item;
    c->cb = rc_secondary(&vk_frame.ctx[c->slot][lane], c);
    if (!c->cb) return;
    rc_prologue(c->cb, &c->start);
    rc_play(c->cb, c->buf, c->n);
    vkEndCommandBuffer(c->cb);
}

void rc_chunk_new(void) {
    RcChunk *c;
    if (vk_record.used >= vk_record.nchunk) {
        if (vk_record.nchunk >= vk_record.capchunk) {
            vk_record.capchunk = vk_record.capchunk ? vk_record.capchunk * 2 : 32;
            vk_record.chunk = xrealloc(vk_record.chunk, (size_t)vk_record.capchunk * sizeof(RcChunk *));
        }
        vk_record.chunk[vk_record.nchunk] = xmalloc(sizeof(RcChunk));
        memset(vk_record.chunk[vk_record.nchunk], 0, sizeof(RcChunk));
        vk_record.nchunk++;
    }
    c = vk_record.chunk[vk_record.used++];
    c->n = 0;
    c->draws = 0;
    c->cb = 0;
    c->start = vk_record.cur;
    c->slot = vk_frame.slot;
    c->depth = vk_targets[vk_record.target].depth != 0;
    c->stencil = c->depth && vk_depth_has_stencil();
    c->samples = vk_targets[vk_record.target].samples;
    c->fmt = vk_targets[vk_record.target].fmt;
}

/* The piece being filled, given to its worker when its lane has room this frame (else it goes on growing). */
static void rc_give(RcChunk *c) {
    int lane = (int)(vk_record.seq % (unsigned)vk_record.workers) + 1;
    if (vk_record.lane_given[lane] >= RC_SEC_MAX) return;
    vk_record.lane_given[lane]++;
    jobs_push(vk_record.jobs, (int)vk_record.seq, rc_record, c, 0);
    vk_record.seq++;
    vk_record.given++;
    vk_record.busy = 1;
    rc_chunk_new();
}

static void rc_put(int type, const void *p, size_t size) {
    RcChunk *c = vk_record.chunk[vk_record.used - 1];
    uint32_t t = (uint32_t)type, z = (uint32_t)((size + 7u) & ~(size_t)7u);
    if (c->n + 8u + z > c->cap) {
        size_t cap = c->cap ? c->cap : 4096;
        while (cap < c->n + 8u + z) cap *= 2;
        c->buf = xrealloc(c->buf, cap);
        c->cap = cap;
    }
    memcpy(c->buf + c->n, &t, 4);
    memcpy(c->buf + c->n + 4, &z, 4);
    memcpy(c->buf + c->n + 8, p, size);
    c->n += 8u + z;
    rc_track(&vk_record.cur, type, p);
    /* (a pass kept in the list for its depth prepass alone, without workers: one piece, played at its end) */
    if ((type == RC_DRAW || type == RC_DRAWI) && ++c->draws >= vk_record.chunk_draws && vk_record.workers > 0) rc_give(c);
}

/* A command of the pass being recorded: to the list, or straight to the frame's command buffer. */
void rc_cmd(int type, const void *p, size_t size) {
    if (type == RC_DRAW || type == RC_DRAWI) vk_record.ndraws++;
    if (vk_record.defer) {
        rc_put(type, p, size);
        if (vk_prepass.armed) pre_mirror(type, p, size);
    } else {
        rc_emit(vk_frame.draw, type, p);
    }
}

/* The pass's pieces given up (the device lost): the workers' work waited for, the list emptied. */
void rc_abandon(void) {
    if (vk_record.busy) jobs_drain(vk_record.jobs);
    vk_record.busy = 0;
    vk_record.given = 0;
    vk_record.used = 0;
    vk_record.defer = 0;
}

/* The pool of recording threads: RecordThreads (rfpc.ini or --RecordThreads; -1 the useful count, 0 none: every
   command straight to the frame's command buffer, as before), pieces of RecordChunk draws. */
void rc_setup(void) {
    int want = pc_setting_int("RecordThreads", -1);
    vk_record.chunk_draws = pc_setting_int("RecordChunk", 64);
    if (vk_record.chunk_draws < 8) vk_record.chunk_draws = 8;
    if (want < 0) want = vk_frame.threads > 1 ? 1 : 0; /* measured: one worker gains as much as two or three (§32) */
    if (want > vk_frame.threads - 1) want = vk_frame.threads - 1;
    if (want > 0) {
        vk_record.jobs = jobs_create("rfpc_record", want, THREAD_CORE_ANY, 256 * 1024);
        if (vk_record.jobs && jobs_workers(vk_record.jobs) == 0) {
            jobs_free(vk_record.jobs);
            vk_record.jobs = 0;
        }
    }
    vk_record.workers = vk_record.jobs ? jobs_workers(vk_record.jobs) : 0;
    vk_record.want = -1;
    pc_log("vulkan: passes recorded by %d thread(s) beside the main one (RecordThreads %d), pieces of %d draws",
           vk_record.workers, pc_setting_int("RecordThreads", -1), vk_record.chunk_draws);
}
/* The end of a pass kept in the list: begun on the primary, then its one piece played there, or its last piece
   recorded here while the workers end theirs, all waited for and executed in their order. */
void rc_pass_end(void) {
    RcChunk *last = vk_record.chunk[vk_record.used - 1];
    int i, k = 0;
    uint64_t t0;
    /* the main view's depth prepass first (vk_prepass), when it has one */
    pre_pass();
    if (!vk_record.given) {
        begin_rendering(vk_frame.draw, vk_record.target, vk_record.clear, 0);
        rc_play(vk_frame.draw, last->buf, last->n);
        vk_record.used = 0;
        return;
    }
    if (last->n) rc_record(last, 0, 0);
    t0 = thread_now_us();
    jobs_drain(vk_record.jobs);
    vk_record.busy = 0;
    vk_stats.rec_wait_us += thread_now_us() - t0;
    vk_record.acc_wait += thread_now_us() - t0;
    if (vk_record.capcbs < vk_record.used) {
        vk_record.capcbs = vk_record.used * 2;
        vk_record.cbs = xrealloc(vk_record.cbs, (size_t)vk_record.capcbs * sizeof(VkCommandBuffer));
    }
    for (i = 0; i < vk_record.used; i++) {
        RcChunk *c = vk_record.chunk[i];
        if (!c->n) continue;
        if (!c->cb) {
            /* no secondary could be had by its worker: recorded here (its commands are never left out) */
            rc_record(c, 0, 0);
            if (!c->cb) {
                pc_log("vulkan: a piece of a pass could not be recorded (no command buffer): %d draws left out",
                       c->draws);
                continue;
            }
        }
        vk_record.cbs[k++] = c->cb;
    }
    begin_rendering(vk_frame.draw, vk_record.target, vk_record.clear,
                    VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT);
    if (k) vkCmdExecuteCommands(vk_frame.draw, (uint32_t)k, vk_record.cbs);
    /* the primary's state is undefined after secondaries: the next commands straight to it set everything again */
    cmd_forget();
    vk_stats.rec_passes++;
    vk_stats.rec_chunks += (unsigned)k;
    vk_record.acc_chunks += (unsigned)k;
    vk_record.used = 0;
    vk_record.given = 0;
}
