#ifndef ACCU64_RESIDENT_LW_JUMP_LAYOUT_H
#define ACCU64_RESIDENT_LW_JUMP_LAYOUT_H

#include "dcache/cached_ld_return_layout.h"

/* The timed addresses reuse LCR1's scratch reservation. */
#define RLJ_CODE        CLR_RUNNER
#define RLJ_FRAME       CLR_FRAME
#define RLJ_LIVE        CLR_LIVE
#define RLJ_CODE_MAX    0x400
#define RLJ_BODY        0x200
#define RLJ_HOPS        4
#define RLJ_STEP        32
#define RLJ_TARGET      28
#define RLJ_JUMP        8
#define RLJ_LOADS       24
#define RLJ_LINKS       40
#define RLJ_VISITED     56
#define RLJ_ALU         60
#define RLJ_STORED      64
#define RLJ_TRACE_BYTES 68

#endif
