#ifndef ACCU64_DCACHE_INDEX_H
#define ACCU64_DCACHE_INDEX_H

#define DCACHE_INDICES 512
#define DCACHE_INDEX_PRIMED_DIRTY 128
#define DCACHE_INDEX_STARTUP_CHECKS 17
#define DCACHE_INDEX_PROFILE_CHECKS 129
#define DCACHE_INDEX_RDRAM_PAGE_BYTES 0x800
#define DCACHE_INDEX_BEFORE 20
#define DCACHE_INDEX_AFTER 76
#define DCACHE_INDEX_HALVES 132

/* Guard state immediately precedes the existing snapshot, on the same row. */
#define DCACHE_INDEX_GUARD_LO -32
#define DCACHE_INDEX_GUARD_HI -28
#define DCACHE_INDEX_PERIOD -24
#define DCACHE_INDEX_ORIGIN -20
#define DCACHE_INDEX_PREFIX -16
#define DCACHE_INDEX_OPENING -12
#define DCACHE_INDEX_WAVE_FIRST -8
#define DCACHE_INDEX_PHASE_TARGET -4
#define DCACHE_INDEX_WAVE_COUNT 13
#define DCACHE_INDEX_WAVE_STAMPS -84
#define DCACHE_INDEX_WAVE_SAVE -152
#define DCACHE_INDEX_WAVE_TERMINAL -88
#define DCACHE_INDEX_WAVE_BIT 1024
#define DCACHE_INDEX_CLOSE_SHORT 64

#ifndef __ASSEMBLER__
#include "accu64.h"
#include "rdram_fixtures.h"

enum { DCACHE_INDEX_FIRST = 32, DCACHE_INDEX_ARMS = 4, DCACHE_INDEX_REPEATS = 4 };

struct dcache_index_devices {
    uint32_t sp, dpc, start, end, current, clock, buffer_busy, pipe_busy;
    uint32_t ai, ai_length, mi, pi, si, vi;
};

struct dcache_index_sample {
    uint32_t count, cached_before, backing_before, backing_after, stale_after;
    struct dcache_index_devices before, after;
    uint32_t halves;
};

struct dcache_index_guard {
    uint32_t lower, upper, period, origin, prefix, opening;
    uint32_t wave_first, phase_target;
};

struct dcache_index_wave_report {
    uint16_t sweeps, delayed, max_extra;
    uint16_t first_bad, expected_lo, expected_hi, actual;
    uint16_t edge_lo, edge_hi, first_allowed, last_allowed;
    uint16_t window_first, phase, clocks;
    uint16_t stamps[DCACHE_INDEX_WAVE_COUNT];
};
struct dcache_index_trace {
    uint32_t dirty, minimum, maximum, median2;
    int32_t offset2;
    unsigned repeats, prefix, step_count;
    uint16_t steps[DCACHE_INDEX_PROFILE_CHECKS];
    struct dcache_index_wave_report wave;
    struct dcache_index_guard guards[DCACHE_INDEX_REPEATS];
    struct dcache_index_sample samples[DCACHE_INDEX_REPEATS];
};

/* Separate cache fixtures initialize this aligned buffer before each use. */
#define accu_dcache_scratch ACCU_SCRATCH_ARRAY(dcache_scratch, uint32_t)
extern const struct accu_test accu_dcache_index_tests[];
volatile const struct dcache_index_trace *accu_dcache_index_trace(unsigned id);
#endif

#endif
