#pragma once

#include "sp_dma_break.h"

#include <stdint.h>

struct break_plan { uint32_t address, phase, gap, mask; };
struct break_sample {
    uint32_t early, issue_lo, issue_hi, read_lo, read_hi, next, value, prior_lo, prior_hi;
};

extern const uint32_t sp_dma_break_rsp[], sp_dma_break_offer[], sp_dma_break_stop[], sp_dma_break_end[];
extern void accu_sp_dma_break_sample(struct break_sample *, const struct break_plan *);
