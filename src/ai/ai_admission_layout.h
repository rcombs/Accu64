#ifndef ACCU64_AI_ADMISSION_LAYOUT_H
#define ACCU64_AI_ADMISSION_LAYOUT_H

#define AIE_ID             422
#define AIP_ID             423
#define AIP_FULL_SCOPE      1
#define AIE_CODE_BYTES     0x1a00
#define AIE_OFFER_OFFSET   0x80
#define AIE_RUNWAY_SLOTS   1536
#define AIE_MAX_GAP        4

#define AIE_PRE_COUNT       0
#define AIE_POST_COUNT      4
#define AIE_RUNWAY_CLOSE    8
#define AIE_RESUME_COUNT   12
#define AIE_ENTRY          16
#define AIE_CAUSE          20
#define AIE_EPC            24
#define AIE_STATUS         28
#define AIE_SAVED_COUNT    32
#define AIE_MI_LO          36
#define AIE_MI             40
#define AIE_MI_HI          44
#define AIE_ACKED_MI       48
#define AIE_BEFORE_ERET    52
#define AIE_SAMPLE_BYTES   56
#define AIE_RI_OPEN        56
#define AIE_RI_CLOSE       60
#define AIP_TAP_OPEN       56
#define AIP_TAP_WORD       60
#define AIP_SAMPLE_BYTES   64
#define AIP_RI_OPEN        64
#define AIP_RI_CLOSE       68
#define AIP_WORK_BYTES     72
#define AIP_ACK_BYTES      0x100

#endif
