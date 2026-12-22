#ifndef ACCU64_COUNT_WARM_REDIRECT_LAYOUT_H
#define ACCU64_COUNT_WARM_REDIRECT_LAYOUT_H

#include "icache/icache_fill_layout.h"

#define UWR_RUNNER ICF_CODE
#define UWR_RUNNER_BYTES 0x260
#define UWR_SOURCE (ICF_ALIAS + 0xe0)
#define UWR_TARGET (ICF_TARGET + 0x80)
#define UWR_BODY_BYTES 32
#define UWR_TARGET_BYTES 64
#define UWR_JALR 16
#define UWR_DELAY 20
#define UWR_MARK_PC 20
#define UWR_AGE 512
#define UWR_WAIT 48000
#define UWR_SEED 0x4c71
#define UWR_SLOT 0x736a
#define UWR_TARGET_MARK 0x614d

#define UWR_ENTRY 0
#define UWR_DEST 4
#define UWR_COUNT 8
#define UWR_INNER 32
#define UWR_LATE 36
#define UWR_OPEN 40
#define UWR_LINK 44
#define UWR_DELAY_VALUE 48
#define UWR_DEST_VALUE 52
#define UWR_ROUTE 56
#define UWR_TARGET_VALUE 60
#define UWR_RI 64
#define UWR_BEFORE 80
#define UWR_AFTER 92
#define UWR_DONE 104
#define UWR_WORK_BYTES 108

#endif
