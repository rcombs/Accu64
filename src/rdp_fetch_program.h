#ifndef ACCU64_RDP_FETCH_PROGRAM_H
#define ACCU64_RDP_FETCH_PROGRAM_H

#define RDP_FETCH_OPENING_SAMPLES 2
#define RDP_FETCH_OPENING_STEP 256
#define RDP_FETCH_PRE_OFFER 512
#define RDP_FETCH_STAMP_BYTES 28
#define RDP_FETCH_FIRST_STAMP 8
#define RDP_FETCH_END_LIMIT 2000000
#define RDP_FETCH_COMPLETION (RDP_FETCH_FIRST_STAMP + 3 * RDP_FETCH_STAMP_BYTES)
#define RDP_FETCH_SP_PROGRESS (RDP_FETCH_COMPLETION + 20)

#ifndef __ASSEMBLER__
#include "rdram_fixtures.h"

struct rdp_fetch_stamp {
    uint32_t lo, hi, end, current, status, mi, cursor_hi;
};

struct rdp_fetch_opening {
    uint32_t write_lo, write_hi;
    struct rdp_fetch_stamp stamp[2 + RDP_FETCH_OPENING_SAMPLES];
};

struct rdp_fetch_offer {
    uint32_t write_lo, write_hi;
    struct rdp_fetch_stamp before, after, terminal;
    uint32_t fetched_lo, fetched_hi, dp_lo, dp_hi, ack;
    uint32_t sp_progress[7];
};

_Static_assert(sizeof(struct rdp_fetch_stamp) == RDP_FETCH_STAMP_BYTES &&
               offsetof(struct rdp_fetch_opening, stamp) == RDP_FETCH_FIRST_STAMP,
               "RDP opening assembly result layout");
_Static_assert(sizeof(struct rdp_fetch_opening) <= ACCU_matched_fetch_sample_BYTES,
               "RDP opening sample scratch capacity");
_Static_assert(offsetof(struct rdp_fetch_offer, before) == RDP_FETCH_FIRST_STAMP &&
               offsetof(struct rdp_fetch_offer, after) == RDP_FETCH_FIRST_STAMP + RDP_FETCH_STAMP_BYTES &&
               offsetof(struct rdp_fetch_offer, terminal) == RDP_FETCH_FIRST_STAMP + 2 * RDP_FETCH_STAMP_BYTES &&
               offsetof(struct rdp_fetch_offer, fetched_lo) == RDP_FETCH_COMPLETION &&
               offsetof(struct rdp_fetch_offer, sp_progress) == RDP_FETCH_SP_PROGRESS &&
               sizeof(struct rdp_fetch_offer) <= ACCU_matched_fetch_sample_BYTES,
               "RDP offer assembly result layout");

extern const uint32_t accu_rdp_fetch_opening[ACCU_MATCHED_FETCH_CODE_BYTES / sizeof(uint32_t)];
extern const uint32_t accu_rdp_fetch_offer[ACCU_MATCHED_FETCH_OFFER_CODE_BYTES / sizeof(uint32_t)];
extern const uint32_t accu_rdp_ring_offer[ACCU_MATCHED_FETCH_OFFER_CODE_BYTES / sizeof(uint32_t)];
typedef void rdp_fetch_opening_fn(uint32_t start, uint32_t target, uint32_t end,
                                  struct rdp_fetch_opening *out);
typedef void rdp_fetch_offer_fn(uint32_t start, uint32_t target, uint32_t end,
                                struct rdp_fetch_offer *out);
#endif

#endif
