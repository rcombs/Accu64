#ifndef ACCU64_CP0_STATE_PROGRAM_H
#define ACCU64_CP0_STATE_PROGRAM_H
#define CP0_COUNT_CODE_BYTES 256
#ifndef __ASSEMBLER__
#include <stdint.h>
struct cp0_count_sample {
    uint32_t before, value[4], restored, readback;
};
extern const uint32_t accu_cp0_count_program[], accu_cp0_count_program_end[];
#endif
#endif
