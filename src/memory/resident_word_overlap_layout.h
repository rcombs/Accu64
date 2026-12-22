#ifndef ACCU64_RESIDENT_WORD_OVERLAP_LAYOUT_H
#define ACCU64_RESIDENT_WORD_OVERLAP_LAYOUT_H

#define RWO_CODE_BYTES   0x500
#define RWO_PAD_OFF      0x2b0
#define RWO_BODY_OFF     0x300
#define RWO_OPEN_OFF     (RWO_BODY_OFF - 40)
#define RWO_COPIES       4
#define RWO_PAIR_SLOTS   4
#define RWO_SLOTS        (RWO_COPIES * RWO_PAIR_SLOTS)
#define RWO_CLOSE_OFF    (RWO_BODY_OFF + RWO_SLOTS * 4)
#define RWO_BASE_CLOCKS   (2 + RWO_SLOTS)
#define RWO_FIRST_I_LINE 0x2c0
#define RWO_I_LINES      5

#define RWO_LOAD_WORD    0x34671ad2
#define RWO_OLD_WORD     0x29e3546b
#define RWO_SENTINEL     0x517b39cf

#define RWO_STAMP        0
#define RWO_ORDERED      24
#define RWO_DPRE         28
#define RWO_DPOST        36
#define RWO_IPRE         44
#define RWO_IPOST        (RWO_IPRE + RWO_I_LINES * 4)
#define RWO_INT_VALUE    84
#define RWO_COP_VALUE    88
#define RWO_TARGET       92
#define RWO_BEFORE_WB    96
#define RWO_ALU_VALUE    100
#define RWO_SAVED_TAG    104
#define RWO_LIVE_BYTES   112

#endif
