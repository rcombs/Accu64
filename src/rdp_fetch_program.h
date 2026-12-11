#ifndef ACCU64_RDP_FETCH_PROGRAM_H
#define ACCU64_RDP_FETCH_PROGRAM_H

#define RDP_FETCH_OPENING_SAMPLES 2
#define RDP_FETCH_OPENING_STEP 256
#define RDP_FETCH_PRE_OFFER 512
#define RDP_FETCH_STAMP_BYTES 28
#define RDP_FETCH_FIRST_STAMP 8

#ifndef __ASSEMBLER__
#include "rdram_fixtures.h"

struct rdp_fetch_stamp {
    uint32_t lo, hi, end, current, status, mi, cursor_hi;
};

struct rdp_fetch_opening {
    uint32_t write_lo, write_hi;
    struct rdp_fetch_stamp stamp[2 + RDP_FETCH_OPENING_SAMPLES];
};

_Static_assert(sizeof(struct rdp_fetch_stamp) == RDP_FETCH_STAMP_BYTES &&
               offsetof(struct rdp_fetch_opening, stamp) == RDP_FETCH_FIRST_STAMP,
               "RDP opening assembly result layout");
_Static_assert(sizeof(struct rdp_fetch_opening) <= ACCU_matched_fetch_sample_BYTES,
               "RDP opening sample scratch capacity");

extern const uint32_t accu_rdp_fetch_opening[ACCU_MATCHED_FETCH_CODE_BYTES / sizeof(uint32_t)];
typedef void rdp_fetch_opening_fn(uint32_t start, uint32_t target, uint32_t end,
                                  struct rdp_fetch_opening *out);
#endif

#endif
