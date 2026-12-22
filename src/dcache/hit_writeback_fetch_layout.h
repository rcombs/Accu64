#ifndef ACCU64_HIT_WRITEBACK_FETCH_LAYOUT_H
#define ACCU64_HIT_WRITEBACK_FETCH_LAYOUT_H

#include "hit_cache_maintenance_layout.h"

#define HWF_CODE_BYTES 0x800
#define HWF_LINE       0x300
#define HWF_FOLLOW     (HWF_LINE + 32)
#define HWF_DUMMY      0x700
#define HWF_STEP       128

#define HWF_PLAN_DATA   0
#define HWF_PLAN_PROBE  4
#define HWF_PLAN_COLD   8
#define HWF_PLAN_AGE   12
#define HWF_PLAN_PHASE 16
#define HWF_PLAN_DIRTY 20
#define HWF_PLAN_GAP   24
#define HWF_PLAN_ORIGIN 28

#define HWF_EDGE        0
#define HWF_RI_BEFORE   8
#define HWF_RI_PREV    12
#define HWF_RI_AFTER   16
#define HWF_BACKING    20
#define HWF_OPEN       24
#define HWF_PRE        36
#define HWF_FIRST      40
#define HWF_READ       52
#define HWF_CLOSE      64
#define HWF_VALUE      76
#define HWF_TAGS_PRE   80
#define HWF_TAGS_POST 104
#define HWF_TRACE_BYTES 128

#endif
