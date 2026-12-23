#ifndef ACCU64_RCP_MIXED_POSTING_LAYOUT_H
#define ACCU64_RCP_MIXED_POSTING_LAYOUT_H

#include "vi/vi_posted_train_layout.h"

#define MPT_CODE       VWT_CODE
#define MPT_OPEN_OFF   0x240
#define MPT_SLOTS      16
#define MPT_PHASE      0
#define MPT_ADDRESS    4
#define MPT_VALUES     16
#define MPT_RI         24
#define MPT_BEAM       40
#define MPT_STAMPS     48
#define MPT_READBACK   88
#define MPT_COMPLETE   92
#define MPT_TAGS       96
#define MPT_WORK_BYTES 108

#ifndef __ASSEMBLER__
#include <stdint.h>

struct mpt_work {
    uint32_t phase, address[3], value[2], ri[4], beam[2], stamp[10], readback, complete, tag[3];
};
#endif

#endif
