#ifndef ACCU64_RDP_END_RAM_LAYOUT_H
#define ACCU64_RDP_END_RAM_LAYOUT_H

#define ERA_CODE 0x801db000
#define ERA_CODE_BYTES 0x300
#define ERA_OPEN 0x180
#define ERA_BODY (ERA_OPEN + 36)
#define ERA_CLOSE (ERA_BODY + 20)
#define ERA_EDGE 24
#define ERA_PRIME_STAMP 40
#define ERA_PRIME_VALUE 44
#define ERA_VALUE 48
#define ERA_USED 52
#define ERA_EARLY 56
#define ERA_SETTLE 512
#define ERA_PRIMER_OFFSET 0x50
#define ERA_PRIMER_WORD 0x624ea18b

#ifndef __ASSEMBLER__
#include <stdint.h>

struct era_sample {
    uint32_t stamp[6], edge[2], ri[2], prime_stamp, prime_value, value, used, early;
};

extern const uint32_t accu_era_image[], accu_era_end[];
typedef void era_sampler(uintptr_t, uintptr_t, struct era_sample *, unsigned);
#endif

#endif
