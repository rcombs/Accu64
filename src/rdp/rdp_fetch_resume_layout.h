#ifndef ACCU64_RDP_FETCH_RESUME_LAYOUT_H
#define ACCU64_RDP_FETCH_RESUME_LAYOUT_H

#define FRT_CODE          0x801db000
#define FRT_BODY_OFFSET   0x3c0
#define FRT_IMAGE_BYTES   0x400
#define FRT_BODY_WORDS    8
#define FRT_IMEM          0xa4001a00
#define FRT_PRIMER        0xa01db3e0
#define FRT_OTHER         0xa01dbbe0
#define FRT_PRIME_WORD    0x42d5706b
#define FRT_MARK          0x2360
#define MIR_HOT_SUFFIX    (FRT_CODE + FRT_BODY_OFFSET + 40)
#define MIR_LOCAL_SUFFIX  (FRT_IMEM + 64)
#define MIR_NEXT          (FRT_IMEM + 28)

#define FRT_SETTLE        192
#define FRT_LAUNCH        288
#define FRT_BEFORE        0
#define FRT_AFTER         28
#define FRT_OPEN          56
#define FRT_CLOSE         68
#define FRT_EDGE          80
#define FRT_RI            88
#define FRT_PRIME         96
#define FRT_COUNT         108
#define FRT_CLOCK         112
#define FRT_TAG           116
#define FRT_DONE          120
#define FRT_POINTER       124
#define FRT_SAMPLE_BYTES  128

#ifndef __ASSEMBLER__
#include <stdint.h>

struct frt_reference {
    uint32_t open[3], close[3], value;
};

struct frt_sample {
    struct frt_reference ref[2];
    uint32_t open[3], close[3], edge[2], ri[2], prime_lo, prime_hi, prime_value;
    uint32_t count, clock, marker, done, pointer;
};

extern const uint32_t frt_image[], frt_image_end[], frt_body[], frt_call[], frt_resume[];

static inline void frt_run(struct frt_sample *live, uintptr_t body, uint32_t origin, unsigned phase)
{
    ((void (*)(struct frt_sample *, uintptr_t, uint32_t, unsigned))FRT_CODE)(live, body, origin, phase);
}
#endif

#endif
