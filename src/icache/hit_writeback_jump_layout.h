#ifndef ACCU64_HIT_WRITEBACK_JUMP_LAYOUT_H
#define ACCU64_HIT_WRITEBACK_JUMP_LAYOUT_H

#include "posted_double_refill_layout.h"

#define HWJ_CODE    PDF_CODE
#define HWJ_LIMIT   PDF_LIMIT
#define HWJ_TARGET  PDF_FINAL
#define HWJ_NEAR     3
#define HWJ_SETTLED  128
#define HWJ_PREFIX   (HWJ_SETTLED - HWJ_NEAR - 4)
#define HWJ_DATA_REMOTE  0x801a2880
#define HWJ_DATA_SHARED  0x80222880
#define HWJ_PRIME_CODE   0xa0220900
#define HWJ_PRIME_OTHER  0xa0224900
#define HWJ_DIRTY_WORD   0x4276d5af

#define HWJ_COUNTS     0
#define HWJ_LAUNCH     24
#define HWJ_EDGE       28
#define HWJ_RI         36
#define HWJ_PRE        44
#define HWJ_POST       60
#define HWJ_OLD        76
#define HWJ_PRIME      80
#define HWJ_BACKING    84
#define HWJ_DONE       88
#define HWJ_TRACE_SIZE 92

#define HWJ_PLAN_DATA   0
#define HWJ_PLAN_PRIME  4
#define HWJ_PLAN_COLD   8
#define HWJ_PLAN_DIRTY 12
#define HWJ_PLAN_AGE   16
#define HWJ_PLAN_ORIGIN 20
#define HWJ_PLAN_PHASE 24

#endif
