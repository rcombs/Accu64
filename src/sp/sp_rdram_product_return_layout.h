#ifndef ACCU64_SP_RDRAM_PRODUCT_RETURN_LAYOUT_H
#define ACCU64_SP_RDRAM_PRODUCT_RETURN_LAYOUT_H

#include "rdram_fixtures.h"

#define RPT_CODE_OFFSET    0x3b000
#define RPT_CODE           (ACCU_SCRATCH_BASE + RPT_CODE_OFFSET)
#define RPT_WRAPPER        0x400
#define RPT_CODE_BYTES     0x420
#define RPT_LINK_OFFSET    16
#define RPT_DATA_OFFSET    0x704
#define RPT_OUTPUT         ((RPT_CODE + RPT_DATA_OFFSET) | 0x20000000)
#define RPT_LIVE_OFFSET    (RPT_CODE_OFFSET + 0x800)
#define RPT_LEAF           0xa4001200
#define RPT_LEAF_BYTES     32

#define RPT_A              0x13579bdf
#define RPT_B              0x2468ace1
#define RPT_HI             0x02c03a92
#define RPT_LO             0x8b51d2ff
#define RPT_GUARD          0x7d2a18c6

#define RPT_WRAPPER_PC     72
#define RPT_PHASE          76
#define RPT_ORIGIN         80
#define RPT_AGE            84
#define RPT_BANK           88
#define RPT_OPEN           96
#define RPT_CLOSE          108
#define RPT_CALL           120
#define RPT_RETURN         124
#define RPT_LINK           128
#define RPT_RETURNED       132
#define RPT_PRODUCT_HI     136
#define RPT_PRODUCT_LO     140
#define RPT_HILO_HI        144
#define RPT_HILO_LO        148
#define RPT_RI_OPEN        152
#define RPT_RI_CLOSE       156
#define RPT_RI_END         160
#define RPT_DONE           164
#define RPT_LIVE_BYTES     168

#endif
