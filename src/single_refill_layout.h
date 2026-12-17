#ifndef ACCU64_SINGLE_REFILL_LAYOUT_H
#define ACCU64_SINGLE_REFILL_LAYOUT_H

#define SRU_CODE          0x801a6000
#define SRU_LIVE          0x801b1c00
#define SRU_DEMAND        0x801bc140
#define SRU_CODE_BYTES    0x500
#define SRU_BODY_OFF      0x280
#define SRU_OPEN_OFF      (SRU_BODY_OFF - 40)
#define SRU_SLOTS         6
#define SRU_CLOSE_OFF     (SRU_BODY_OFF + SRU_SLOTS * 4)
#define SRU_FIRST_I_LINE  (SRU_BODY_OFF - 64)
#define SRU_I_LINES       5
#define SRU_EDGE_AGE      240

#define SRU_STAMP         0
#define SRU_ORDERED       24
#define SRU_RI            28
#define SRU_GPR           36
#define SRU_FPR           48
#define SRU_FCSR          68
#define SRU_IPRE          72
#define SRU_IPOST         92
#define SRU_DPRE          112
#define SRU_DPOST         116
#define SRU_SAVED_TAG     120
#define SRU_EDGE          128
#define SRU_PRIME         136
#define SRU_ANCHORED      140
#define SRU_LIVE_BYTES    144

#define SRU_WORD          0x3f51a2b3
#define SRU_POISON        0x3f012345
#define SRU_LEFT          0x3fc00000
#define SRU_RIGHT         0x40200000
#define SRU_PRODUCT       0x40700000

#endif
