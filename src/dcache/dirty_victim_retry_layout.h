#ifndef ACCU64_DIRTY_VICTIM_RETRY_LAYOUT_H
#define ACCU64_DIRTY_VICTIM_RETRY_LAYOUT_H

#include "hit_writeback_prior_page_layout.h"

#define DVR_DEMAND (HWP_SLOT + HWP_LAST * 16)
#define DVR_SUCCESSOR (HWP_SLOT + HWP_SLOTS * 16 + (6 + HWP_GAP_SLOTS) * 4)
#define DVR_CODE_BYTES 0x800
#define DVR_DMA_BYTES 128

#define DVR_DIRTY       0
#define DVR_TARGET      4
#define DVR_ORIGIN      8
#define DVR_PHASE      12

#define DVR_EDGE        0
#define DVR_RI          8
#define DVR_PRE_TAG    12
#define DVR_POST_TAG   16
#define DVR_OFFER      20
#define DVR_OPEN       28
#define DVR_ISSUE      40
#define DVR_READ_OPEN  44
#define DVR_CLOSE      48
#define DVR_DEMAND_WORD 60
#define DVR_VALUE      64

#define DVR_PUB_PLAN_TARGET 0
#define DVR_PUB_PLAN_ORIGIN 4
#define DVR_PUB_PLAN_PHASE  8
#define DVR_PUB_PLAN_LEN   12
#define DVR_PUB_PLAN_PRIME 16

#define DVR_PUB_EDGE     0
#define DVR_PUB_RI       8
#define DVR_PUB_GATE    12
#define DVR_PUB_OFFER   24
#define DVR_PUB_CLOSE   32
#define DVR_PUB_VALUE   44
#define DVR_PUB_PRIME   48

#endif
