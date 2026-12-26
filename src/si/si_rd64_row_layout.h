#ifndef ACCU64_SI_RD64_ROW_LAYOUT_H
#define ACCU64_SI_RD64_ROW_LAYOUT_H

#include "si_rd64_steered_layout.h"

#define RDR_SCOPE_FIRST 0x138
#define RDR_SCOPE_LAST 0x148

#define RDR_LOAD_AT 368
#define RDR_PRIMER 372
#define RDR_ORIGIN 376
#define RDR_FALLBACK 380
#define RDR_PRIME_OPEN 384
#define RDR_PRIME_CLOSE 396
#define RDR_PRIME_VALUE 408
#define RDR_BANK_LO 412
#define RDR_BANK_HI 416
#define RDR_EXPIRED_STEPS 420
#define RDR_EXPIRED_MASK 424
#define RDR_SHAM 428
#define RDR_TRACE_BYTES 432

/* Measured from the first Count tap, before the LW at tap +7. */
#define RDR_PRIME_AT 2048
#define RDR_TAP_TO_LW 7
#define RDR_HISTORY_BUDGET 6144
#define RDR_BANK_SETTLE 94
#define RDR_PAUSE_LO 40
#define RDR_BANK_DEADLINE 9375 /* 200 us at NTSC Count speed, as in refresh.c. */
#define RDR_H_TOTAL_MIN 1016
#define RDR_H_TOTAL_MAX 1023

#endif
