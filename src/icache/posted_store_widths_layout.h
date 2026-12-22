#ifndef ACCU64_POSTED_STORE_WIDTHS_LAYOUT_H
#define ACCU64_POSTED_STORE_WIDTHS_LAYOUT_H

#include "vi/vi_posted_train_layout.h"

#define PSW_CODE       VWT_CODE
#define PSW_OPEN_OFF   0x240
#define PSW_SLOTS      16
#define PSW_STRIDE     8
#define PSW_RAM        0xa01b0a00
#define PSW_DMEM       0xa4000a00
#define PSW_HIGH       0x13579be0
#define PSW_LOW        0x2468acf1

#define PSW_PHASE      0
#define PSW_ADDRESS    4
#define PSW_RI         8
#define PSW_BEAM       24
#define PSW_STAMPS     32
#define PSW_VALUE      80
#define PSW_TAGS       84
#define PSW_WORK_BYTES 96

#endif
