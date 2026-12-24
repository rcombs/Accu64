#ifndef ACCU64_VI_POSTED_IFETCH_LAYOUT_H
#define ACCU64_VI_POSTED_IFETCH_LAYOUT_H

#include "vi_posted_train_layout.h"

#define VIF_CODE       VWT_CODE
#define VIF_OPEN_OFF   0x240
#define VIF_NEXT_OFF   0x2a0
#define VIF_DUMMY_OFF  0x440
#define VIF_GAP        6

#define VIF_PHASE      0
#define VIF_INVALIDATE 4
#define VIF_RI         8
#define VIF_BEAM       24
#define VIF_STAMP      32
#define VIF_PRE_TAGS   72
#define VIF_POST_TAGS  84
#define VIF_CONTROL    96
#define VIF_WORK_BYTES 100

#define VIR_OPEN_OFF     0x440
#define VIR_END_OFF      0x4a0
#define VIR_DUMMY_OFF    0x4c0
#define VIR_PRE_TAGS     VIF_WORK_BYTES
#define VIR_POST_TAGS    (VIR_PRE_TAGS + 8)
#define VIR_WIDTH        336

#define VIH_DATA         VWT_TARGET
#define VIH_VALUE        320
#define VIH_ALU_VALUE    0x2469
#define VIH_ORIGIN       VIF_WORK_BYTES
#define VIH_D_PRE        (VIH_ORIGIN + 4)
#define VIH_D_POST       (VIH_ORIGIN + 8)
#define VIH_LOADED       (VIH_ORIGIN + 12)
#define VIH_ALU          (VIH_ORIGIN + 24)

#endif
