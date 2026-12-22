#ifndef ACCU_RDP_SUSTAINED_RSP_CLOCK_H
#define ACCU_RDP_SUSTAINED_RSP_CLOCK_H

#include <stdint.h>

struct sca_cut { uint32_t lo, value, hi; };

struct sca_clock {
    uint32_t end, first, second, store, observer, stage;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t offer_lo, offer_hi;
    struct sca_cut before_sp;
    uint32_t release_lo, release_hi, sp_last_lo, sp_last_hi, sp_first_lo, sp_first_hi, cause;
    uint32_t iterations, next;
    struct sca_cut current;
    uint32_t dpc_status;
    struct sca_cut dp_last, dp_first;
    uint32_t pre_tags[2], post_tags[2], reserved[2];
};

#endif
