#ifndef ACCU64_FETCH_EXECUTION_OVERLAP_LAYOUT_H
#define ACCU64_FETCH_EXECUTION_OVERLAP_LAYOUT_H

#include "sequential_issue_stall_layout.h"

#define FXO_WARM 0
#define FXO_COLD 1
#define FXO_UNCACHED 2
#define FXO_DMEM 3
#define FXO_IMEM 4
#define FXO_RUNNER_BYTES 0x800

#define FXO_LEFT 0x12345678f1234567
#define FXO_RIGHT 0x2345678902345679
#define FXO_MARK_HI 0x1375
#define FXO_MARK_LO 0x6ce1
#define FXO_END SIS_LIVE_BYTES
#define FXO_HI (FXO_END + 8)
#define FXO_LO (FXO_HI + 8)
#define FXO_LIVE_BYTES (FXO_LO + 8)

#endif
