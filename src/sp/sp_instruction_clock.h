#ifndef ACCU64_SP_INSTRUCTION_CLOCK_H
#define ACCU64_SP_INSTRUCTION_CLOCK_H

#include <stdint.h>

struct sim_clock {
    uint32_t address, d_seed, entry, i_seed, target;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t release_lo, release_hi;
    uint32_t open_before, open, entered, entered_after, close, close_after, value, cookie;
    uint32_t negative_lo, negative_hi, positive_lo, positive_hi, cause;
    uint32_t i_before, next_before, d_before, i_after, next_after, d_after, saved_lo, saved_hi;
};

struct sie_prior {
    uint32_t address, lo, hi, value;
};

#endif
