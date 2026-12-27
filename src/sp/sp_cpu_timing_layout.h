#ifndef ACCU64_SP_CPU_TIMING_LAYOUT_H
#define ACCU64_SP_CPU_TIMING_LAYOUT_H

#define SCT_RUNNER_BYTES 0x400
#define SCT_TARGET       0
#define SCT_DATA         4
#define SCT_SEED         8
#define SCT_ORIGIN      12
#define SCT_PHASE       16
#define SCT_SPAN        20
#define SCT_SAMPLE      24

#define SCT_EDGE        24
#define SCT_VALUE       32
#define SCT_RI_AGE      64
#define SCT_CODE_OFFSET 0x1000
#define SCT_CHAIN_OFFSET 0xa00

#endif
