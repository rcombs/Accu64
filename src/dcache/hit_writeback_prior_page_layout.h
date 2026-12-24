#ifndef ACCU64_HIT_WRITEBACK_PRIOR_PAGE_LAYOUT_H
#define ACCU64_HIT_WRITEBACK_PRIOR_PAGE_LAYOUT_H

#include "hit_cache_maintenance_layout.h"

#define HWP_SLOT          0x200
#define HWP_SLOTS         25
#define HWP_LAST          24
#define HWP_EARLY         16
#define HWP_STEP          16
#define HWP_GAP_SLOTS     32

#define HWP_PLAN_PRIMARY   0
#define HWP_PLAN_EARLY     4
#define HWP_PLAN_DIRTY     8
#define HWP_PLAN_LEAD     12
#define HWP_PLAN_GAP      16
#define HWP_PLAN_READ     20

#define HWP_EDGE          0
#define HWP_PRIOR_RI     12
#define HWP_FINAL_RI     16
#define HWP_GATE         20
#define HWP_OPEN         24
#define HWP_ISSUE        28
#define HWP_SYNC         32
#define HWP_READ_OPEN    36
#define HWP_READ_CLOSE   40
#define HWP_READ_VALUE   44
#define HWP_WIT_CLOSE    48
#define HWP_WIT_VALUE    52
#define HWP_PRE          56
#define HWP_POST         (HWP_PRE + 4 * HWP_SLOTS)
#define HWP_TRACE_BYTES  (HWP_POST + 4 * HWP_SLOTS)

#define MWR_OPEN0    HWP_TRACE_BYTES
#define MWR_OPEN1    (MWR_OPEN0 + 4)
#define MWR_ISSUE1   (MWR_OPEN1 + 4)
#define MWR_CLOSE1   (MWR_ISSUE1 + 4)
#define MWR_CLOSE2   (MWR_CLOSE1 + 4)

#endif
