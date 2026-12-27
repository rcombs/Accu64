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

#endif
