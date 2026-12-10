#ifndef ACCU64_REFILL_REFRESH_LAYOUT_H
#define ACCU64_REFILL_REFRESH_LAYOUT_H

#define RR_CODE_BYTES 1024
#define RR_LINES 4
#define RR_EDGE_TIMEOUT 12288
#define RR_SETTLE 94
#define RR_PRE_LEAD 152
#define RR_ENABLE 0x20000

#define RR_PLAN_DATA 0
#define RR_PLAN_WORK 4
#define RR_PLAN_PAUSE 8
#define RR_PLAN_AGE 12
#define RR_PLAN_PRIME 16
#define RR_PLAN_ARMED 20
#define RR_PLAN_HOT 24
#define RR_PLAN_BANK 28

#define RR_EDGE_LO 0
#define RR_EDGE_HI 4
#define RR_EDGE_WORD 8
#define RR_GATE_START 12
#define RR_PRE_LO 16
#define RR_PRE_HI 20
#define RR_PRE_WORD 24
#define RR_LINE_CLOCKS 28
#define RR_STOP 60
#define RR_POST_LO 64
#define RR_POST_HI 68
#define RR_POST_WORD 72
#define RR_GATE_STOP 76
#define RR_HASH 80
#define RR_PRIME 84
#define RR_DONE 88
#define RR_SAMPLE_BYTES 92

#endif
