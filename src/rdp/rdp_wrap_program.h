#ifndef ACCU64_RDP_WRAP_PROGRAM_H
#define ACCU64_RDP_WRAP_PROGRAM_H

#define WRAP_IMAGE_BYTES 0x1000
#define WRAP_EVENTS 5
#define WRAP_GFX_ENTRY 0x520
#define WRAP_AUDIO_ENTRY 0x620
#define WRAP_GFX_RESUME 0x578
#define WRAP_OBSERVATION 0x700
#define WRAP_AI_BYTES 512
#define WRAP_AI_NEXT 8192
#define WRAP_AUDIO_FIRST 8500
#define WRAP_GFX_SECOND 12500
#define WRAP_AUDIO_SECOND 21000
#define WRAP_GFX_FINAL 25000
#define WRAP_SNAPSHOT_BYTES 28
#define WRAP_SP_BYTES 32
#define WRO_HANDOFF 140
#define WRO_TERMINAL 168
#define WRO_SP 196
#define WRO_DP 356
#define WRO_ACK 364
#define WRO_CURRENT 372
#define WRO_AI 380
#define WRO_BEAM 388
#define WRO_AFTER_ACK 392
#define WRO_FAILED 396
#define WRAP_RUN_BYTES 416

#define WRAP_PLAN_START 0
#define WRAP_PLAN_NEXT 4
#define WRAP_PLAN_END 8
#define WRAP_PLAN_LIMIT 12
#define WRAP_PLAN_ALIGN_LIMIT 16
#define WRAP_PLAN_PCM 20
#define WRAP_PLAN_PIXELS 24
#define WRAP_PLAN_FINISHED 28
#define WRAP_PLAN_SEGMENTS 32
#define WRAP_PLAN_EPOCH 36
#define WRAP_PLAN_LAST_DP 40
#define WRAP_PLAN_LAST_END 44
#define WRAP_PLAN_LAST_SHORT 48
#define WRAP_PLAN_ACCEPTED 52
#define WRAP_PLAN_SAVE 64
#define WRAP_PLAN_BYTES 144

#ifndef __ASSEMBLER__
#include "rdp_vi_retrace.h"
#include <stddef.h>

struct wrap_snapshot {
    struct rdp_vi_bracket tick;
    uint32_t start, end, current, status, mi;
};
struct wrap_sp {
    struct rdp_vi_bracket release, irq;
    uint32_t pc, status, mi, after_ack;
};
struct live_wrap_run {
    struct wrap_snapshot edge[WRAP_EVENTS], handoff, terminal;
    struct wrap_sp sp[WRAP_EVENTS];
    struct rdp_vi_bracket dp, ack, current;
    uint32_t ai[2], beam, after_ack, failed, pixels[4];
};
struct wrap_plan {
    uint32_t start_bus, next, end, limit, align_limit, pcm, pixels;
    uint32_t finished, segments, epoch, last_dp, last_end, last_short, accepted;
    uint32_t reserved[2];
    uint64_t save[10];
};
_Static_assert(sizeof(struct wrap_snapshot) == WRAP_SNAPSHOT_BYTES &&
               sizeof(struct wrap_sp) == WRAP_SP_BYTES &&
               sizeof(struct live_wrap_run) == WRAP_RUN_BYTES &&
               offsetof(struct live_wrap_run, handoff) == WRO_HANDOFF &&
               offsetof(struct live_wrap_run, terminal) == WRO_TERMINAL &&
               offsetof(struct live_wrap_run, sp) == WRO_SP &&
               offsetof(struct live_wrap_run, dp) == WRO_DP &&
               offsetof(struct live_wrap_run, ack) == WRO_ACK &&
               offsetof(struct live_wrap_run, current) == WRO_CURRENT &&
               offsetof(struct live_wrap_run, ai) == WRO_AI &&
               offsetof(struct live_wrap_run, beam) == WRO_BEAM &&
               offsetof(struct live_wrap_run, after_ack) == WRO_AFTER_ACK &&
               offsetof(struct live_wrap_run, failed) == WRO_FAILED,
               "Copied graphics wrap result layout");
_Static_assert(sizeof(struct wrap_plan) == WRAP_PLAN_BYTES &&
               offsetof(struct wrap_plan, finished) == WRAP_PLAN_FINISHED &&
               offsetof(struct wrap_plan, segments) == WRAP_PLAN_SEGMENTS &&
               offsetof(struct wrap_plan, epoch) == WRAP_PLAN_EPOCH &&
               offsetof(struct wrap_plan, last_dp) == WRAP_PLAN_LAST_DP &&
               offsetof(struct wrap_plan, accepted) == WRAP_PLAN_ACCEPTED &&
               offsetof(struct wrap_plan, save) == WRAP_PLAN_SAVE,
               "Copied graphics wrap plan layout");
extern const uint32_t accu_rdp_wrap_program[WRAP_IMAGE_BYTES / sizeof(uint32_t)];
typedef void rdp_wrap_program_fn(struct live_wrap_run *, struct wrap_plan *);
#endif
#endif
