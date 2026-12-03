#ifndef ACCU64_DCACHE_INDEX_H
#define ACCU64_DCACHE_INDEX_H

#define DCACHE_INDICES 512
#define DCACHE_INDEX_BEFORE 20
#define DCACHE_INDEX_AFTER 76

#ifndef __ASSEMBLER__
#include "accu64.h"

enum { DCACHE_INDEX_FIRST = 32, DCACHE_INDEX_ARMS = 4, DCACHE_INDEX_REPEATS = 4 };

struct dcache_index_devices {
    uint32_t sp, dpc, start, end, current, clock, buffer_busy, pipe_busy;
    uint32_t ai, ai_length, mi, pi, si, vi;
};

struct dcache_index_sample {
    uint32_t count, cached_before, backing_before, backing_after, stale_after;
    struct dcache_index_devices before, after;
};

struct dcache_index_trace {
    uint32_t dirty, minimum, maximum, median2;
    int32_t offset2;
    struct dcache_index_sample samples[DCACHE_INDEX_REPEATS];
};

/* Separate cache fixtures initialize this aligned buffer before each use. */
extern uint32_t accu_dcache_scratch[DCACHE_INDICES * 4];
extern const struct accu_test accu_dcache_index_tests[];
volatile const struct dcache_index_trace *accu_dcache_index_trace(unsigned id);
#endif

#endif
