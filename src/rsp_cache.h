#ifndef ACCU64_RSP_CACHE_H
#define ACCU64_RSP_CACHE_H

#define RSP_CACHE_TAG_ARM 3
#define RSP_CACHE_CONFLICT_ARM 4
#define RSP_CACHE_DIRTY_CONFLICT_ARM 5
#define RSP_CACHE_CONFLICT_DISTANCE 0x2000
#define RSP_CACHE_TAG_BEFORE_OFFSET 100
#define RSP_CACHE_TAG_AFTER_OFFSET 104
#define RSP_CACHE_TAG_FRESH_OFFSET 108
#define RSP_CACHE_CONFLICT_OFFSET 112
#define RSP_CACHE_EXTERNAL_WORD 0x821b92f0
#define RSP_CACHE_REPLACEMENT_WORD 0x8fb65543

#ifndef __ASSEMBLER__
#include <stdint.h>

enum {
    RSP_CACHE_CACHED = 279, RSP_CACHE_UNCACHED, RSP_CACHE_SEPARATE,
    RSP_CACHE_WRITEBACK_TAG = 289, RSP_CACHE_WRITEBACK_CONFLICT, RSP_CACHE_DIRTY_CONFLICT,
};

struct rsp_cache_conflict {
    uint32_t external, cached, replacement, backing;
};

struct rsp_cache_sample {
    uint32_t backing_before_cache, cached, backing_after_cache, dmem[4];
    uint32_t mem, dram, length, pc;
};

struct rsp_cache_trace {
    uint32_t initial, neighbor, refilled;
    struct rsp_cache_sample before, after;
    uint32_t tag_before, tag_after, tag_fresh;
    struct rsp_cache_conflict conflict;
};

volatile const struct rsp_cache_trace *accu_rsp_cache_trace(unsigned id);
#endif

#endif
