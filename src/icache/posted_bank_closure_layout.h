#ifndef ACCU64_POSTED_BANK_CLOSURE_LAYOUT_H
#define ACCU64_POSTED_BANK_CLOSURE_LAYOUT_H
#include "posted_double_refill_layout.h"

#define PBC_CODE PDF_CODE
#define PBC_TARGET PDF_FIRST
#define PBC_LIVE PDF_LIVE
#define PBC_CODE_BYTES PDF_LIMIT
#define PBC_SINK 0xa0406100
#define PBC_OTHER 0xa0406900
#define PBC_TARGET_PRIME 0xa01a0500
#define PBC_AGE 384
#define PBC_STORED 0x1d5c6970
#define PBC_DIRTY 0x47bdc0a3
#define PBC_RESULT 0x631d
#define PBC_MARKER 0x2ac8

#define PBC_COLD 8
#define PBC_CONTROL 2
#define PBC_WRITE_OTHER 4
#define PBC_PRE_DIRTY 16

#define PBC_STAMPS 0
#define PBC_SLOT 24
#define PBC_EDGES 32
#define PBC_RI 48
#define PBC_TAGS 56
#define PBC_PRIMES 64
#define PBC_WITNESS 76
#define PBC_GATE 80
#define PBC_DONE 84
#define PBC_BANK_STATUS 88
#define PBC_PRE_STATUS 96

#endif
