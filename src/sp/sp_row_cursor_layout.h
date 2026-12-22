#ifndef ACCU64_SP_ROW_CURSOR_LAYOUT_H
#define ACCU64_SP_ROW_CURSOR_LAYOUT_H

#define SCU_CODE       0x600
#define SCU_GAP_MAX    160
#define SCU_RSP_ENTRY  0x100
#define SCU_IN_DRAM    0x040
#define SCU_IN_MEM     0x044
#define SCU_IN_LEN     0x048
#define SCU_OUT_POLLS  0x04c
#define SCU_PRIMER     0x700
#define SCU_LOCAL      0x800

#define SCU_PLAN_ORIGIN  0
#define SCU_PLAN_PHASE   4
#define SCU_PLAN_READ    8
#define SCU_PLAN_GAP     12
#define SCU_PLAN_PRIME   16
#define SCU_PLAN_AGE     20

#define SCU_EDGE       0
#define SCU_RI         8
#define SCU_RELEASE    12
#define SCU_OPEN       20
#define SCU_TAP        32
#define SCU_IRQ        44
#define SCU_POST       56
#define SCU_BYTES      68

#endif
