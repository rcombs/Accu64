#ifndef ACCU64_AI_IDLE_REFILL_LAYOUT_H
#define ACCU64_AI_IDLE_REFILL_LAYOUT_H

#define AI_REFILL_CODE_BYTES 512
#define AIR_ADDRESS 0
#define AIR_LENGTH 4
#define AIR_DUE 8
#define AIR_REG 12
#define AIR_DELAY 16
#define AIR_BEAM 20
#define AIR_DAC_PHASE 32
#define AIR_WRITE 44
#define AIR_SAMPLES 52
#define AIR_SAMPLE_COUNT 5
#define AIR_LIVE_BYTES 112

#ifndef __ASSEMBLER__
#include <stdint.h>

struct ai_refill_sample {
    uint32_t lo, hi, value;
};

struct ai_refill_live {
    uint32_t address, length, due, reg, delay;
    struct ai_refill_sample beam, dac;
    uint32_t write_lo, write_hi;
    struct ai_refill_sample samples[AIR_SAMPLE_COUNT];
};

extern const uint32_t accu_ai_idle_refill_program[];
#endif
#endif
