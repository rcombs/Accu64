#ifndef ACCU64_PIF_ROM_READ_LAYOUT_H
#define ACCU64_PIF_ROM_READ_LAYOUT_H

#include "rdram_fixtures.h"

#define PRR_CODE          (ACCU_SCRATCH_BASE + ACCU_SI_STREAM_CODE_OFFSET)
#define PRR_CODE_BYTES    0x400
#define PRR_ROM_FIRST     0xbfc00000
#define PRR_ROM_LAST      0xbfc007bc
#define PRR_PIF_RAM       0xbfc007fc
#define PRR_QUIET         8192
#define PRR_PERIOD        48
#define PRR_BASE_GAP      (176 * PRR_PERIOD)
#define PRR_GAP_OVERHEAD  8

#define PRR_PRE_STATUS    0
#define PRR_PRE_MI        4
#define PRR_QUIET_START   8
#define PRR_ANCHOR_OPEN   12
#define PRR_ANCHOR_CLOSE  24
#define PRR_ANCHOR_VALUE  36
#define PRR_OPEN          40
#define PRR_CLOSE         52
#define PRR_FIRST_USE     64
#define PRR_SECOND_USE    68
#define PRR_FIRST_VALUE   72
#define PRR_SECOND_VALUE  76
#define PRR_POST_STATUS   80
#define PRR_POST_MI       84
#define PRR_POST_COUNT    88
#define PRR_TRACE_BYTES   92

#endif
