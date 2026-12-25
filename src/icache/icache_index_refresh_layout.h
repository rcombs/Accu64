#pragma once

#include "icache_index_timing_layout.h"
#include "rdram/ri_collision_layout.h"

#define IRE_RUN            (IC_INDEX_CODE + 0x100)
#define IRE_BYTES          0x600
#define IRE_WORK           (IC_INDEX_TARGET + 0x5000)
#define IRE_CONFIRM_AGE    480

#define IRE_ORIGIN         0
#define IRE_OFFSET         4
#define IRE_PHASE          8
#define IRE_ENTRY          12
#define IRE_OPERAND        16
#define IRE_BANK           20
#define IRE_PRE            24
#define IRE_CONFIRM        48
#define IRE_FOLLOW         60
#define IRE_EDGE           72
#define IRE_STAMP          76
#define IRE_TAIL_COUNT     100
#define IRE_BODY_COUNT     104
#define IRE_CURSOR         112
#define IRE_BEFORE         116
#define IRE_AFTER          124
#define IRE_DONE           132
#define IRE_SAVED          136
#define IRE_WORK_BYTES     208
