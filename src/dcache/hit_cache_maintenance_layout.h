#ifndef ACCU64_HIT_CACHE_MAINTENANCE_LAYOUT_H
#define ACCU64_HIT_CACHE_MAINTENANCE_LAYOUT_H

#include "rdram_fixtures.h"

#define HCM_CODE_OFFSET 0x06000
#define HCM_CODE        (ACCU_SCRATCH_BASE + HCM_CODE_OFFSET)
#define HCM_CODE_BYTES  0x600
#define HCM_SLOT        0x280
#define HCM_DATA_OFFSET 0x0a000
#define HCM_PEER_OFFSET 0x0c000
#define HCM_TEXT_OFFSET 0x0d000
#define HCM_ALT_OFFSET  0x11000
#define HCM_D_LINES     25
#define HCM_I_LINES     13
#define HCM_DIRTY_WORD  0x71946a1d
#define HCM_MARKER      0x6d3b

#define HCM_PLAN_TARGET   0
#define HCM_PLAN_RESIDENT 4
#define HCM_PLAN_LINES    8
#define HCM_PLAN_STRIDE  12
#define HCM_PLAN_DIRTY   16
#define HCM_PLAN_I       20
#define HCM_PLAN_AGE     24

#define HCM_EDGE         0
#define HCM_PRIOR_RI    12
#define HCM_FINAL_RI    16
#define HCM_GATE        20
#define HCM_OPEN        24
#define HCM_ISSUE       28
#define HCM_SYNC        32
#define HCM_ORDERED     36
#define HCM_VALUE       40
#define HCM_NEXT_LO     44
#define HCM_NEXT_HI     48
#define HCM_NEXT_VALUE  52
#define HCM_NEXT_TAG    56
#define HCM_OPEN_PREV   HCM_NEXT_LO
#define HCM_ORDERED_NEXT HCM_NEXT_HI
#define HCM_PRE         60
#define HCM_POST        (HCM_PRE + 4 * HCM_D_LINES)
#define HCM_TRACE_BYTES (HCM_POST + 4 * HCM_D_LINES)

#endif
