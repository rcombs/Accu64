#ifndef ACCU64_CART_SP_STACK_RELOAD_LAYOUT_H
#define ACCU64_CART_SP_STACK_RELOAD_LAYOUT_H

#include "cart_data_store_layout.h"

#define CSJ_ID 4055
#define CSJ_FORWARD 4
#define CSJ_REVERSE 5
#define CSJ_COMPACT 6

#define CSJ_COPY CDS_COPY
#define CSJ_STRIDE CDS_MAP_PAGE
#define CSJ_STUB 64
#define CSJ_STUB_BYTES 12
#define CSJ_SP_TARGET 0xa4000140
#define CSJ_DMEM_SOURCE 0xa4000f6c
#define CSJ_IMEM_SOURCE 0xa4001f6c
#define CSJ_IMEM_SINK 0xa4001a00
#define CSJ_DELAY 0x7923

#define CSJ_ENTRY 0
#define CSJ_TARGET 4
#define CSJ_SOURCE 8
#define CSJ_ORIGIN 12
#define CSJ_PHASE 16
#define CSJ_EXPECTED 20
#define CSJ_STAMPS 36
#define CSJ_TAPS 60
#define CSJ_EDGE 72
#define CSJ_RI 80
#define CSJ_AFTER 88
#define CSJ_READS 92
#define CSJ_MARKER 108
#define CSJ_WORK_BYTES 112

#endif
