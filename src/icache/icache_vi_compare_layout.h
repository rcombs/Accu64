#ifndef ACCU64_ICACHE_VI_COMPARE_LAYOUT_H
#define ACCU64_ICACHE_VI_COMPARE_LAYOUT_H

#define IVC_COMPARE_LINE 210
#define IVC_FORWARD_ARGUMENT 15
#define IVC_REVERSE_ARGUMENT 16
#define IVD_FORWARD_ARGUMENT 17
#define IVD_REVERSE_ARGUMENT 18
#define IVC_STACK_TOP 0x200
#define IVC_CODE_HOLE 0x400
#define IVC_CODE_RESUME 0x440
#define IVC_CODE_BYTES 0x600

#define IVC_ANCHOR 0
#define IVC_FOLLOW 16
#define IVC_RI_BEFORE 32
#define IVC_RI_AFTER 36
#define IVC_PRE_OPEN 40
#define IVC_OPEN 44
#define IVC_CLOSE 48
#define IVC_POST_CLOSE 52
#define IVC_GATE 56
#define IVC_VALUE 60
#define IVC_TAG_BEFORE 64
#define IVC_TAG_AFTER 72
#define IVC_RETURN_A 80
#define IVC_RETURN_B 84
#define IVC_ARM 88
#define IVC_COMPLETE 92
#define IVC_TRACE_BYTES 96

#define IVC_HOT 0
#define IVC_REFILL 1
#define IVC_CAUSE 2
#define IVC_CURRENT 3
#define IVD_WORD 4

/* #2497's data line and its same-page prime. */
#include "rdram/ri_collision_layout.h"
#define IVD_DATA RCS_DATA
#define IVD_PRIME RCD_SAME_PRIME
#define IVD_PRIME_LEAD 288

#endif
