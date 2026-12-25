#ifndef ACCU64_SI_UPLOAD_STORE_LAYOUT_H
#define ACCU64_SI_UPLOAD_STORE_LAYOUT_H

#include "si_store_clock_layout.h"

#define PUC_FORWARD 0x44
#define PUC_REVERSE 0x48
#define PUC_CODE PWC_CODE
#define PUC_CODE_BYTES 0x600
#define PUC_EPOCH 48
#define PUC_SETTLED 4128
#define PUC_LAST_GAP 960
#define PUC_STEP 96
#define PUC_STORE_CLOCK 8

#define PUC_REF 0
#define PUC_REF_VALUE 12
#define PUC_PRE_STATUS 16
#define PUC_PRE_MI 20
#define PUC_UPLOAD 24
#define PUC_UPLOAD_EDGES 36
#define PUC_ACK 68
#define PUC_OPEN 84
#define PUC_CLOSE 96
#define PUC_READ_OPEN 108
#define PUC_READ_CLOSE 120
#define PUC_READ_VALUE 132
#define PUC_STORE_EDGES 136
#define PUC_POST_STATUS 168
#define PUC_POST_MI 172
#define PUC_BANK_LO     176
#define PUC_BANK_HI     180
#define PUC_BANK_WORD   184
#define PUC_TRACE_BYTES 192

#endif
