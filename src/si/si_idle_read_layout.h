#ifndef ACCU64_SI_IDLE_READ_LAYOUT_H
#define ACCU64_SI_IDLE_READ_LAYOUT_H

#include "rdram_fixtures.h"

#define SIL_RUNNER       (ACCU_SCRATCH_BASE + ACCU_SI_STREAM_CODE_OFFSET)
#define SIL_CODE_BYTES   0x400
#define SIL_TARGET_OFF   0xc0

#define SIL_PRE_LO        0
#define SIL_PRE_HI        4
#define SIL_PRE_STATUS    8
#define SIL_PRE_MI       12
#define SIL_QUIET_START  16
#define SIL_PRIOR_LO     20
#define SIL_PRIOR_HI     24
#define SIL_PRIOR_VALUE  28
#define SIL_READ_LO      32
#define SIL_READ_HI      36
#define SIL_READ_VALUE   40
#define SIL_POST_STATUS  44
#define SIL_POST_MI      48
#define SIL_POST_HI      52
#define SIL_TRACE_BYTES  56

#endif
