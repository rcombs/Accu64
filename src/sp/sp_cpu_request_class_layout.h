#ifndef ACCU64_SP_CPU_REQUEST_CLASS_LAYOUT_H
#define ACCU64_SP_CPU_REQUEST_CLASS_LAYOUT_H

#include "rdram_fixtures.h"
#include "rdp/rdp_cache_pressure_layout.h"

#define CRC_CODE (ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET)
#define CRC_CODE_BYTES 0x800
#define CRC_PAD 112
#define CRC_I_MARKER 0x53ac
#define CRC_NEW_WORD 0x7952be46
#define CRC_NEW_TAIL 0x1da04c7b

#define CRC_ADDRESS 0
#define CRC_TARGET 4
#define CRC_SEED 8
#define CRC_PREP 12
#define CRC_DELAY 16
#define CRC_ORIGIN 20
#define CRC_PHASE 24
#define CRC_PRIME 28
#define CRC_FENCE_ADDRESS 44
#define CRC_EDGE 48
#define CRC_RI 56
#define CRC_PRIMED 60
#define CRC_RELEASE 84
#define CRC_RELEASED 96
#define CRC_OPEN 100
#define CRC_CLOSE 112
#define CRC_VALUE 124
#define CRC_TAG_BEFORE 128
#define CRC_TAG_AFTER 136
#define CRC_FENCE 144
#define CRC_FENCE_WORD 156
#define CRC_IRQ 160
#define CRC_TAIL_WORD 168
#define CRC_TAIL_CLOSE 172
#define CRC_PREP_BACKING 176
#define CRC_SAVE 184
#define CRC_VICTIM_BACKING 248

/* Preparation flags. The two targets share an index for the D-cache miss. */
#define CRC_PREP_D 1
#define CRC_PREP_DIRTY 2
#define CRC_PREP_I_HOT 4

#ifndef __ASSEMBLER__
#include <stdint.h>

struct crc_trace {
    uint32_t edge[2], ri, prime[2][3], release[3], released, open[3], close[3], value;
    uint32_t before[2], after[2], fence[3], fenced_word, irq[2], tail_word, tail_close, prep_backing, reserved;
};

struct crc_live {
    uint32_t address, target, seed, prep, delay, origin, phase, prime[4], fence_address;
    struct crc_trace trace;
    uint64_t saved[8];
};

extern const uint32_t crc_image[], crc_end[], crc_operation[], crc_release[], crc_close[];
extern const uint32_t crc_prep_read[], crc_no_backing[];
extern const uint32_t crc_finish[], crc_capture_backing[], crc_capture_backing_end[];
#endif

#endif
