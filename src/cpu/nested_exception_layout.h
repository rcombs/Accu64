#ifndef ACCU64_NESTED_EXCEPTION_LAYOUT_H
#define ACCU64_NESTED_EXCEPTION_LAYOUT_H
#include "rdram_fixtures.h"

/* Private tail of the shared 128-byte trap scratch, after its 64-byte frame. */
#define NEC_RA_OFFSET 0x3040
#define NEC_RA_UNCACHED ((ACCU_SCRATCH_BASE + NEC_RA_OFFSET) | 0x20000000)

#endif
