#ifndef ACCU64_CART_DATA_STORE_LAYOUT_H
#define ACCU64_CART_DATA_STORE_LAYOUT_H

#include "cart_issuer_posting_layout.h"

#define CDS_CODE CPW_CODE
#define CDS_VIRTUAL 0x04000000
#define CDS_PAGE 512
#define CDS_MAP_PAGE 4096
#define CDS_COPY 80
#define CDS_COPIES 32
#define CDS_SHORT 36
#define CDS_WARM 72
#define CDS_WORD 0xb85e2167
#define CDS_MARKER 0x6270
#define CDS_AGE VWT_AGE
#define CDS_QUIET_LIMIT 2910

#define CDS_ENTRY 0
#define CDS_SOURCE 4
#define CDS_ORIGIN 8
#define CDS_PHASE 12
#define CDS_STAMPS 16
#define CDS_TAPS 40
#define CDS_EDGE 52
#define CDS_RI 60
#define CDS_AFTER 68
#define CDS_VALUE 72
#define CDS_TAG 76
#define CDS_WORK_BYTES 80

#endif
