#ifndef ACCU64_RDP_QUEUED_REFILL_SAMPLE_H
#define ACCU64_RDP_QUEUED_REFILL_SAMPLE_H

#include "rdp_queued_refill_layout.h"

#include <stdint.h>

struct cut { uint32_t lo, value, hi; };
struct slot { uint32_t gate, lo, hi, data, tag_before, tag_after; };
struct clock {
    uint32_t start, end, demand, seed, age, count, port, mode, match;
    uint32_t prior_beam, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct slot slots[QDR_SLOTS];
    struct cut prior, first;
    uint32_t done;
};

#endif
