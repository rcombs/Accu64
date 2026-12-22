#ifndef ACCU64_SP_READ_VICTIMS_REFRESH_LAYOUT_H
#define ACCU64_SP_READ_VICTIMS_REFRESH_LAYOUT_H

#define BVR_RUNNER        0x801b8000
#define BVR_CODE_BYTES    0x480
#define BVR_BURST         0x801aaa20
#define BVR_BURST_BYTES   0x160
#define BVR_STACK         0x8019def8
#define BVR_PERIOD        2979
#define BVR_LEAD          12
#define BVR_SOLO_LEAD     5

#define BVR_OFFSET        0
#define BVR_POLARITY      4
#define BVR_PARKED        8
#define BVR_GATE          12
#define BVR_INITIAL       16
#define BVR_PRE           20
#define BVR_POST_READ     56
#define BVR_POST          68
#define BVR_IRQ           92
#define BVR_STAGE         100
#define BVR_PHASE_BYTES   104

#endif
