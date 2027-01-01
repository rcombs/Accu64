#ifndef ACCU64_REFRESH_CONTENTION_H
#define ACCU64_REFRESH_CONTENTION_H

#define REFRESH_SAMPLE_START 16
#define REFRESH_SAMPLE_LOWER 20
#define REFRESH_SAMPLE_UPPER 24
#define REFRESH_SAMPLE_EDGES 28
#define REFRESH_SAMPLE_BEFORE 32
#define REFRESH_SAMPLE_AFTER 36
#define REFRESH_SAMPLE_VALUE 40
#define REFRESH_DEVICE_CODE 0x80286000
#define REFRESH_DEVICE_BYTES 0x100
#define REFRESH_SP_FIRST_POLL 6000
#define REFRESH_RDP_FIRST_POLL 13000

#define REFRESH_RING_BASE 0xa0276000
#define REFRESH_RING_CODE_BYTES 0x800
#define REFRESH_RING_BLOCKS 40
#define REFRESH_RING_LONG 8
#define REFRESH_RING_STRIDE 96
#define REFRESH_RING_PERIOD 1479
#define REFRESH_RING_FIRST (10 * REFRESH_RING_PERIOD + 60)

#define REFRESH_HOT_CODE_BYTES 0x300
#define REFRESH_HOT_TRIPS 0
#define REFRESH_HOT_OPEN 4
#define REFRESH_HOT_CLOSE 12
#define REFRESH_HOT_POST 20
#define REFRESH_HOT_CHANGES 32
#define REFRESH_HOT_FIRST 36
#define REFRESH_HOT_LAST 40
#define REFRESH_HOT_POINTER 44

#ifndef __ASSEMBLER__
#include "accu64.h"
enum {
    REFRESH_CONTENTION_FIRST = 1200,
    REFRESH_CONTENTION_GROUPS = 5,
    REFRESH_CONTENTION_PHASES = 16,
    REFRESH_CONTENTION_SAMPLES = 64
};
struct refresh_contention_sample {
    uint32_t phase, automatic, edge_lo, edge_hi;
    uint32_t start, lower, upper, edges, before, after, value;
};
struct refresh_hot_sample {
    uint32_t trips, open[2], close[2], post[3];
    uint32_t changes, first, last, pointer;
};
struct text_chunk;
typedef void (*refresh_text_line)(struct text_chunk *, const char *, ...);
extern const struct accu_test accu_refresh_contention_tests[];
void accu_refresh_contention_batch(bool);
bool accu_refresh_contention_workspace_available(void);
void accu_refresh_contention_emit(unsigned, struct text_chunk *, refresh_text_line);
#endif
#endif
