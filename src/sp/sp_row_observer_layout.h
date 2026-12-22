#ifndef ACCU64_SP_ROW_OBSERVER_LAYOUT_H
#define ACCU64_SP_ROW_OBSERVER_LAYOUT_H

#define SOC_CODE_BYTES   0x600
#define SOC_RSP_PC       0x100
#define SOC_LOCAL        0x800
#define SOC_PRIME_LOCAL  0x700
#define SOC_IN_DRAM      0x040
#define SOC_IN_LOCAL     0x044
#define SOC_IN_LENGTH    0x048
#define SOC_OUT_POLLS    0x04c
#define SOC_OUT_DONE     0x050
#define SOC_DONE         0x615d
#define SOC_MAX_POLLS    2048
#define SOC_PAD_SLOTS    4

#define SOC_AGE          384
#define SOC_FIRST        24
#define SOC_PERIOD       64
#define SOC_CAUSE_OFFSET 44
#define SOC_SLOTS        24
#define SOC_SLOT_BYTES   24
#define SOC_PLAN_PHASE   0
#define SOC_PLAN_OFFSET  4
#define SOC_PLAN_REG     8
#define SOC_PLAN_PRIME  12

#define SOC_EDGE         0
#define SOC_RI           8
#define SOC_OPENING     12
#define SOC_INITIAL     24
#define SOC_PRIME       28
#define SOC_RELEASE     32
#define SOC_COUNT       40
#define SOC_RI_CLOSE    44
#define SOC_TRACE       48
#define SOC_WORK_BYTES  (SOC_TRACE + SOC_SLOTS * SOC_SLOT_BYTES)

#endif
