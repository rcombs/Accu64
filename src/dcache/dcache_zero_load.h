#ifndef ACCU64_DCACHE_ZERO_LOAD_H
#define ACCU64_DCACHE_ZERO_LOAD_H

#include "accu64.h"

struct sample {
    uint32_t delay, edge_lo, edge_hi, previous, current, start, first_eight,
        end, end_beam, end_beam_count, alias_start, alias_end, target_start, target_end, first_store;
};

unsigned accu_dcache_zero_scale_load(uint32_t *, uint32_t *, volatile struct sample *);
unsigned accu_dcache_zero_scale_ring(uint32_t *, uint32_t *, volatile struct sample *, bool);

#endif
