#ifndef ACCU64_RDP_NARROW_OFFER_H
#define ACCU64_RDP_NARROW_OFFER_H

#include "rdp_raster_service.h"

#define NARROW_OFFER_CODE_BYTES 1024
#define NARROW_HANDOFF_AGE 18432
#define NARROW_OFFER_FIRST_END 68
#define NARROW_OFFER_TAP_AGE 72
#define NARROW_OFFER_PIXEL_ADDRESS 76
#define NARROW_OFFER_CUT 80
#define NARROW_OFFER_PRE 104
#define NARROW_OFFER_PIXEL 128
#define NARROW_OFFER_EXTENSION 140
#define NARROW_OFFER_SAMPLE_BYTES 148

#ifndef __ASSEMBLER__
struct narrow_offer_cut {
    uint32_t lo, current, status, mi, end, hi;
};
struct narrow_offer_sample {
    struct raster_sample endpoints;
    uint32_t first_end, tap_age, pixel_address;
    struct narrow_offer_cut cut, pre;
    uint32_t pixel_lo, pixel, pixel_hi, extension_lo, extension_hi;
};
extern const uint32_t accu_narrow_offer_poll[], accu_narrow_offer_store[];
#endif
#endif
