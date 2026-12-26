#ifndef ACCU64_SI_COUNT_BRIDGE_LAYOUT_H
#define ACCU64_SI_COUNT_BRIDGE_LAYOUT_H

#include "si_read_recovery_layout.h"

#define SCB_FORWARD 0x30
#define SCB_REVERSE 0x34
#define SCB_RUNNER SIL_RUNNER
#define SCB_CODE_BYTES SIL_CODE_BYTES
#define SCB_SP 0xa4001800
#define SCB_SP_BYTES 32
#define SCB_MARK 0x56b4
#define SCB_SI_ACTIVE 0x100b
#define SCB_MI_SI 2
#define SCB_GAPS 6
#define SCB_BANK_SETTLE 128

#define SCB_FIRST_OPEN 0
#define SCB_FIRST_CLOSE 12
#define SCB_PRE 24
#define SCB_POST 36
#define SCB_SECOND_OPEN 48
#define SCB_SECOND_CLOSE 60
#define SCB_WORD 72
#define SCB_SI 80
#define SCB_MI 92
#define SCB_WAIT 104
#define SCB_MARKER 108
#define SCB_DONE 112
#define SCB_SEED 116
#define SCB_BANK_EDGE 120
#define SCB_BANK_WORD 128
#define SCB_SAVED 136
#define SCB_LIVE_BYTES 200

#ifndef __ASSEMBLER__
struct accu_result;
void accu_si_count_bridge(struct accu_result *, unsigned);
#endif

#endif
