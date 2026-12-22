#ifndef ACCU64_SP_ROW_CADENCE_LAYOUT_H
#define ACCU64_SP_ROW_CADENCE_LAYOUT_H

#define SRC_CODE_BYTES    0x400
#define SRC_RSP_PC        0x100
#define SRC_LOCAL         0x800
#define SRC_PRIMER_LOCAL  0x700
#define SRC_IN_DRAM       0x040
#define SRC_IN_LOCAL      0x044
#define SRC_IN_LENGTH     0x048
#define SRC_OUT_POLLS     0x04c
#define SRC_OUT_DONE      0x050
#define SRC_MARKER        0x3cb7
#define SRC_MAX_POLLS     2048
#define SRC_MAX_COUNT     4096
#define SRC_TAPS          5
#define SRC_TAP_START     64

#define SRC_PLAN_AGE      0
#define SRC_PLAN_ORIGIN   4
#define SRC_PLAN_PHASE    8
#define SRC_PLAN_OBSERVE  12
#define SRC_PLAN_PRIME    16

#define SRC_EDGE          0
#define SRC_RI            8
#define SRC_RELEASE       12
#define SRC_OPENING       20
#define SRC_INITIAL_CAUSE 32
#define SRC_CAUSE_EDGE    36
#define SRC_TAP_TRACE     48
#define SRC_TAP_COUNT     108
#define SRC_COMPLETE      112
#define SRC_TRACE_BYTES   116

#endif
