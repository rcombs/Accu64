#ifndef ACCU64_CP0_STATE_PROGRAM_H
#define ACCU64_CP0_STATE_PROGRAM_H
#define CP0_COUNT_CODE_BYTES 256
#define CP0_PHASE_CODE_BYTES 0x200
/* One clock from the opening MFC0, then 24 independent NOPs. */
#define CP0_PHASE_SPAN 25
#ifndef __ASSEMBLER__
#include <stdint.h>
struct cp0_count_sample {
    uint32_t before, value[4], restored, readback;
};
extern const uint32_t accu_cp0_count_program[], accu_cp0_count_program_end[];
struct cp0_phase_sample {
    uint32_t origin, stamp[6];
};
extern const uint32_t accu_cp0_phase_program[];
#endif
#endif
