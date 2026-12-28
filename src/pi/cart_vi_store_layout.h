#ifndef ACCU64_CART_VI_STORE_LAYOUT_H
#define ACCU64_CART_VI_STORE_LAYOUT_H

#include "cart_data_store_layout.h"

#define CVS_COPY 48
#define CVS_STRIDE (CVS_COPY * CDS_COPIES)
#define CVS_ENTRY 0
#define CVS_ORIGIN 4
#define CVS_PHASE 8
#define CVS_ADDRS 12
#define CVS_VALUES 28
#define CVS_OPEN 44
#define CVS_CLOSE 56
#define CVS_TAPS 68
#define CVS_EDGE 76
#define CVS_RI 84
#define CVS_AFTER 92
#define CVS_READS 96
#define CVS_WORK_BYTES 112
#define CLO_REDIRECT 144
#define CLO_HOT_PAD 148
#define CLO_PAD_OFFSET 0x440
#define CLO_PAD_STRIDE 32
#define CLO_EDGE_COPY_OFF (CLO_PAD_OFFSET + 3 * CLO_PAD_STRIDE)
#define CLO_EDGE_ROM_OFF 0x600
#define CLO_RESUME_OFFSET 32
#define CLO_BASE_PAGES 18

#endif
