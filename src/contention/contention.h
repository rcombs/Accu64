#ifndef ACCU64_CONTENTION_H
#define ACCU64_CONTENTION_H

#define MIX_DATA 0
#define MIX_DELAY 4
#define MIX_LOCK 8
#define MIX_SLOT0 12
#define MIX_SLOT1 28
#define MIX_SLOT2 44
#define MIX_PRE 60
#define MIX_POST 72
#define MIX_ELAPSED 84
#define MIX_FINAL 88
#define MIX_EDGE_LO 92
#define MIX_EDGE_HI 96
#define MIX_EDGE_FAIL 100
#define MIX_START 104
#define MIX_DP_BASE 108
#define MIX_LOAD_OPEN 112
#define MIX_SIZE 116
#define MIX_MATCHED_CODE 0x80203f00
#define MIX_MATCHED_BYTES 0x400
#define MIX_OFFER_AGE 128
#define MIX_WARM_HALF_LINES 64
#define MIX_SI_BANK_AGE 384
#define MIX_SI_OFFER_AGE 512
#define MIX_RI_BANK_SHIFT 16
#define MIX_RI_ENABLE_BANK_MASK 3

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct contention_slot {
    uint32_t trigger, value, busy_address, mask;
};
struct contention_sample {
    uint32_t data, delay, lock;
    struct contention_slot slot[3];
    uint32_t pre[3], post[3], elapsed, final;
    uint32_t edge_lo, edge_hi, edge_fail, start;
    uint32_t dp_base, load_open;
};
_Static_assert(sizeof(struct contention_sample) == MIX_SIZE, "contention assembly size");
_Static_assert(offsetof(struct contention_sample, pre) == MIX_PRE, "contention witness offset");
_Static_assert(offsetof(struct contention_sample, start) == MIX_START, "contention phase offset");
_Static_assert(offsetof(struct contention_sample, load_open) == MIX_LOAD_OPEN, "load Count offset");
void accu_contention_load(struct contention_sample *);
void accu_contention_load_long(struct contention_sample *);
struct accu_result;
bool accu_contention_workspace_available(void);
#endif
#endif
