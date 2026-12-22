#ifndef ACCU64_SP_ACTIVE_ADDRESS_LAYOUT_H
#define ACCU64_SP_ACTIVE_ADDRESS_LAYOUT_H

#define SAR_CODE          0x801a6000
#define SAR_CODE_BYTES    0x600
#define SAR_TRACE         0x801b1c00
#define SAR_PRIMARY_RAM   0x001e9000
#define SAR_PRIMARY_LOCAL 0x000
#define SAR_PRIMARY_BYTES 0xc00
#define SAR_NEXT_RAM      0x001ea600
#define SAR_NEXT_LOCAL    0xf00
#define SAR_NEXT_BYTES    16

#define SAR_COMPACT       0
#define SAR_SPREAD        1
#define SAR_LATE_LENGTH   2
#define SAR_DRAINED       3

#define SAR_MODE          0
#define SAR_DONE          4
#define SAR_LAUNCH        8
#define SAR_BEFORE_MEM    16
#define SAR_BEFORE_DRAM   36
#define SAR_BEFORE_LENGTH 56
#define SAR_AFTER_LENGTH  76
#define SAR_ISSUE_MEM     96
#define SAR_ISSUE_DRAM    104
#define SAR_ISSUE_LENGTH  112
#define SAR_TRACE_BYTES   120

#endif
