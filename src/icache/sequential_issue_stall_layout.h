#ifndef ACCU64_SEQUENTIAL_ISSUE_STALL_LAYOUT_H
#define ACCU64_SEQUENTIAL_ISSUE_STALL_LAYOUT_H

#include "cpu/indexed_map_refill_layout.h"
#include "memory/single_refill_layout.h"

#define SIS_RUNNER IMR_RUNNER
#define SIS_CLOSE_OFF IMR_CLOSE_OFF
#define SIS_RUNNER_BYTES IMR_RUNNER_BYTES
#define SIS_SAME (IMR_SAME - 32)
#define SIS_CROSS (IMR_CROSS - 32)
#define SIS_LIVE IMR_LIVE
#define SIS_BODY_BYTES 128
#define SIS_STALL_OFF 32
#define SIS_NEXT_OFF 64
#define SIS_AGE IMR_AGE
#define SIS_PRIME_OFFSET IMR_PRIME_OFFSET
#define SIS_PRIME 0x53495331

#define SIS_ORIGIN 0
#define SIS_EDGE 4
#define SIS_RI 12
#define SIS_PRIMED 16
#define SIS_READY 20
#define SIS_TAGLO 24
#define SIS_TAGHI 28
#define SIS_BEFORE 32
#define SIS_AFTER 52
#define SIS_STAMP 72
#define SIS_PRODUCT 96
#define SIS_FCSR 100
#define SIS_MASK 104
#define SIS_MARKER 108
#define SIS_LIVE_BYTES 112

#endif
