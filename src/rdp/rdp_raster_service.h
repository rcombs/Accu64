#ifndef ACCU64_RDP_RASTER_SERVICE_H
#define ACCU64_RDP_RASTER_SERVICE_H

#define RASTER_CODE 0x801a8000
#define RASTER_CODE_BYTES 512
#define RASTER_PHASE 192
#define RASTER_AGE 224
#define RASTER_STEP 384
#define RASTER_LIMIT 16000000
#define RASTER_NARROW_WIDTH 160
#define RASTER_NARROW_ROWS 32
#define RASTER_WIDE_WIDTH 208
#define RASTER_WIDE_ROWS 52

#define RASTER_START 0
#define RASTER_END 4
#define RASTER_PREVIOUS 8
#define RASTER_LINE 12
#define RASTER_EDGE_LO 16
#define RASTER_EDGE_HI 20
#define RASTER_OFFER_LO 24
#define RASTER_OFFER_HI 28
#define RASTER_BEAM 32
#define RASTER_CURSOR_LO 36
#define RASTER_CURSOR_HI 40
#define RASTER_IRQ_LO 44
#define RASTER_IRQ_HI 48
#define RASTER_CURRENT 52
#define RASTER_MI 56
#define RASTER_POLLS 60
#define RASTER_LAST_ACTIVE 64
#define RASTER_SAMPLE_BYTES 68

#include "rdram_fixtures.h"
#define FOOTPRINT_CODE_BYTES ACCU_RASTER_FOOTPRINT_CODE_BYTES
#define FOOTPRINT_LIMIT 32000000
#define FOOTPRINT_CUT_1_POLL 8
#define FOOTPRINT_CUT_2_POLL 32
#define FOOTPRINT_CUT1 68
#define FOOTPRINT_CUT2 88
#define FOOTPRINT_SAMPLE_BYTES 108

#ifndef __ASSEMBLER__
#include <stdint.h>

struct raster_sample {
    uint32_t start, end, previous, line, edge_lo, edge_hi, offer_lo, offer_hi, beam;
    uint32_t cursor_lo, cursor_hi, irq_lo, irq_hi, current, mi, polls, last_active;
};

struct footprint_cut {
    uint32_t lo, hi, current, mi, mi_hi;
};
struct footprint_sample {
    struct raster_sample endpoints;
    struct footprint_cut cuts[2];
};

extern const uint32_t accu_raster_service_poll[], accu_raster_footprint_poll[];
#endif
#endif
