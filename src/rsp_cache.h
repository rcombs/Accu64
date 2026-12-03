#ifndef ACCU64_RSP_CACHE_H
#define ACCU64_RSP_CACHE_H

#include <stdint.h>

enum { RSP_CACHE_CACHED = 279, RSP_CACHE_UNCACHED, RSP_CACHE_SEPARATE };

struct rsp_cache_sample {
    uint32_t backing_before_cache, cached, backing_after_cache, dmem[4];
    uint32_t mem, dram, length, pc;
};

struct rsp_cache_trace {
    uint32_t initial, neighbor, refilled;
    struct rsp_cache_sample before, after;
};

volatile const struct rsp_cache_trace *accu_rsp_cache_trace(unsigned id);

#endif
