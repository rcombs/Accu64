#ifndef ACCU64_HORIZONTAL_RETURN_TO_HIT_LAYOUT_H
#define ACCU64_HORIZONTAL_RETURN_TO_HIT_LAYOUT_H

#include "cpu/load_store_spacing_layout.h"

#define RHT_CLOSE       (LRS_BACKEDGE_OFF + 8)
#define RHT_ALT         (LRS_DEMAND + 0x800)
#define RHT_HIT         (LRS_DEMAND + 16)
#define RHT_SENTINEL    0x7b20e1a9
#define RHT_EDGE_AGE    960
#define RHT_PRIME_LEAD  128
#define RHT_WAIT_LIMIT  117188
#define RHT_REFRESH_AGE 512
#define DHR_PHASE_CODE_BYTES 0x700

#define RHT_STAMPS      0
#define RHT_FIRST       24
#define RHT_ORDERED     36
#define RHT_EDGE        40
#define RHT_BEAM        48
#define RHT_PRIME       60
#define RHT_VALUES      72
#define RHT_DPRE        88
#define RHT_DPOST       96
#define RHT_IPRE        104
#define RHT_IPOST       124
#define RHT_LINE        144
#define RHT_HOT_SEED    148
#define RHT_SAVE_TAG    152
#define RHT_SAVE_REGS   160
#define RHT_LIVE_BYTES  232

/* Additional inputs and witnesses for the placement worker. */
#define RPB_CODE_BYTES  0x680
#define RPB_PRE_ADDR    232
#define RPB_PRE_OPEN    236
#define RPB_PRE_CLOSE   240
#define RPB_PRE_WORD    244
#define RPB_POST_AGE    248
#define RPB_PRE_AGE     2600
#define RPB_POST_SHIFT  2

#endif
