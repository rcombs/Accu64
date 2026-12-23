#ifndef ACCU64_COUNT_TARGET_SUCCESSOR_LAYOUT_H
#define ACCU64_COUNT_TARGET_SUCCESSOR_LAYOUT_H

#include "count_target_refill_layout.h"

#define CTS_ALIAS          0x801a8400
#define CTS_SHAM           0x801a9400
#define CTS_STACK          0x801b1d00
#define CTS_STACK_WORD     0x86c52a19
#define CTS_BODY_BYTES     96
#define CTS_ANCHOR_OFF     0x3c0
#define CTS_TAGS           7
#define CTS_PRE_TAGS       0
#define CTS_POST_TAGS      28
#define CTS_TAGLO          56
#define CTS_TAGHI          60
#define CTS_STAMPS         64
#define CTS_SLOT           88
#define CTS_IMMEDIATE      92
#define CTS_DELAYED        96
#define CTS_CROSS          100
#define CTS_EDGE_LO        104
#define CTS_EDGE_HI        108
#define CTS_ANCHOR_VALID   112
#define CTS_DONE           116
#define CTS_TRACE_BYTES    120
#define CTS_PHASE_ORIGIN   CTS_TRACE_BYTES
#define CTS_PHASE_RUNNER_BYTES 0x580

#endif
