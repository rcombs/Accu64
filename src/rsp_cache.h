#ifndef ACCU64_RSP_CACHE_H
#define ACCU64_RSP_CACHE_H

#define RSP_CACHE_TAG_ARM 3
#define RSP_CACHE_TAG_BEFORE_OFFSET 100
#define RSP_CACHE_TAG_AFTER_OFFSET 104

#ifndef __ASSEMBLER__
#include <stdint.h>

enum {
    RSP_CACHE_CACHED = 279, RSP_CACHE_UNCACHED, RSP_CACHE_SEPARATE,
    RSP_CACHE_WRITEBACK_TAG = 289,
};

struct rsp_cache_sample {
    uint32_t backing_before_cache, cached, backing_after_cache, dmem[4];
    uint32_t mem, dram, length, pc;
};

struct rsp_cache_trace {
    uint32_t initial, neighbor, refilled;
    struct rsp_cache_sample before, after;
    uint32_t tag_before, tag_after;
};

volatile const struct rsp_cache_trace *accu_rsp_cache_trace(unsigned id);
#endif

#endif
