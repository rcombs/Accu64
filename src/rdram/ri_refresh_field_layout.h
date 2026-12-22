#ifndef ACCU64_RI_REFRESH_FIELD_LAYOUT_H
#define ACCU64_RI_REFRESH_FIELD_LAYOUT_H

#include "cpu/count_target_refill_layout.h"

#define RFH_RUNNER       CTR_RUNNER
#define RFH_CODE_BYTES   0x600
#define RFH_OPEN_OFF     0x220
#define RFH_FINISH_OFF   0x280
#define RFH_TARGET       CTR_TARGET
#define RFH_ALIAS        0x801a8400
#define RFH_SHAM         0x801a9400
#define RFH_DATA         0x801b2a00
#define RFH_DATA_ALIAS   0x801b4a00
#define RFH_BODY_BYTES   64

#define RFH_PRE          0
#define RFH_POST_READ    36
#define RFH_POST         48
#define RFH_GATE         72
#define RFH_OPEN         76
#define RFH_FIRST        80
#define RFH_LOAD         84
#define RFH_CLOSE        88
#define RFH_VALUE        92
#define RFH_PRE_I        96
#define RFH_PRE_D       100
#define RFH_POST_I      104
#define RFH_POST_D      108
#define RFH_STAGE       112
#define RFH_INITIAL     116
#define RFH_TRACE_BYTES 120

#endif
