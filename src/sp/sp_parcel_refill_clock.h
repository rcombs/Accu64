#ifndef ACCU64_SP_PARCEL_REFILL_CLOCK_H
#define ACCU64_SP_PARCEL_REFILL_CLOCK_H

#include <stdint.h>

struct pcr_clock {
    uint32_t address, seed, entry, release_word, expect_irq;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t release_lo, release_hi, load_lo, load_hi, value;
    uint32_t negative_lo, negative_hi, positive_lo, positive_hi, cause;
    uint32_t tag_before, tag_after, saved_lo, saved_hi, reserved;
};

#endif
