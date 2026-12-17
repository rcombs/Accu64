#ifndef ACCU64_LOAD_STORE_SPACING_LAYOUT_H
#define ACCU64_LOAD_STORE_SPACING_LAYOUT_H

#define LRS_CODE          0x801a6000
#define LRS_LIVE          0x801b1c00
#define LRS_DEMAND        0x801bc200
#define LRS_ALIAS         0x2000
#define LRS_PRIME         0x500
#define LRS_PRIME_WORD    0x350671b2
#define LRS_RESIDENT      0x247a10ce
#define LRS_STORE_WORD    0x46278a17
#define LRS_RECORD_BYTES  32
#define LRS_RECORDS       32
#define LRS_EDGE_AGE      240

#define LRS_CODE_BYTES    0x600
#define LRS_PAD_OFF       0x2b0
#define LRS_BODY_OFF      0x300
#define LRS_OPEN_OFF      (LRS_BODY_OFF - 40)
#define LRS_SLOTS         6
#define LRS_TRANSFER_OFF  (LRS_BODY_OFF + 4 * (1 + LRS_SLOTS))
#define LRS_BACKEDGE_OFF  0x330
#define LRS_BODY_CLOCKS   14
#define LRS_FIRST_I_LINE  0x2c0
#define LRS_I_LINES       5

#define LRS_STAMP         0
#define LRS_ORDERED       24
#define LRS_EDGE          28
#define LRS_RI            36
#define LRS_BEAM          44
#define LRS_ANCHORED      52
#define LRS_DEMAND_SUM    56
#define LRS_OP_SUM        60
#define LRS_PRIME_VALUE   64
#define LRS_COLD          68
#define LRS_PRE           72
#define LRS_POST          (LRS_PRE + LRS_RECORDS * 8)
#define LRS_IPRE          (LRS_POST + LRS_RECORDS * 8)
#define LRS_IPOST         (LRS_IPRE + LRS_I_LINES * 4)
#define LRS_SAVED_TAG     (LRS_IPOST + LRS_I_LINES * 4)
#define LRS_SAVED_REGS    (LRS_SAVED_TAG + 8)
#define LRS_LIVE_BYTES    (LRS_SAVED_REGS + 64)

#endif
