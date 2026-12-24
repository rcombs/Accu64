#ifndef ACCU64_HIT_WRITEBACK_COLD_LOOP_LAYOUT_H
#define ACCU64_HIT_WRITEBACK_COLD_LOOP_LAYOUT_H

#include "hit_cache_maintenance_layout.h"

#define HCL_CODE_BYTES 0x800
#define HCL_LINE       0x300
#define HCL_SLOT       (HCL_LINE + 24)
#define HCL_FOLLOW     (HCL_LINE + 32)
#define HCL_DUMMY      0x700

#define HCL_PLAN_DATA    0
#define HCL_PLAN_PRIME   4
#define HCL_PLAN_COLD    8
#define HCL_PLAN_AGE    12
#define HCL_PLAN_PHASE  16
#define HCL_PLAN_DIRTY  20
#define HCL_PLAN_TRIPS  24
#define HCL_PLAN_ORIGIN 28

#define HCL_EDGE      0
#define HCL_RI_BEFORE 8
#define HCL_RI_PRIOR  12
#define HCL_RI_AFTER  16
#define HCL_BACKING   20
#define HCL_OPEN      24
#define HCL_LOOP      36
#define HCL_READ      48
#define HCL_CLOSE     60
#define HCL_VALUE     72
#define HCL_TAGS_PRE  76
#define HCL_TAGS_POST (HCL_TAGS_PRE + 4 * (2 + HCM_D_LINES))

#endif
