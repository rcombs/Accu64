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

#endif
