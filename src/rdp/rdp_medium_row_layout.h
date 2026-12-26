#ifndef ACCU64_RDP_MEDIUM_ROW_LAYOUT_H
#define ACCU64_RDP_MEDIUM_ROW_LAYOUT_H

#define MEDIUM_ROW_SCOPE 1
#define MEDIUM_CONTINUATION_SCOPE 2
#define MEDIUM_PAIR_SCOPE 3
#define MEDIUM_QUEUE_SCOPE 4
#define MEDIUM_QUEUE_TAIL_SCOPE 5
#define MEDIUM_QUEUE_THIRD_SCOPE 6
#define MEDIUM_QUEUE_LATCH_SCOPE 7
#define MEDIUM_MIXED_SCOPE 8
#define MEDIUM_PREOFFER_ID 2431
#define MEDIUM_QUEUE_LOCAL 0x600
#define MEDIUM_THIRD_LOCAL 0x800
#define MEDIUM_THIRD_INPUT 0x340
#define MEDIUM_THIRD_RESULT 0x350
#define MEDIUM_RSP_ENTRY 0x520
#define MEDIUM_INPUT 0x300
#define MEDIUM_RESULT 0x318
#define MEDIUM_BUSY_BEFORE 0x320
#define MEDIUM_BUSY_AFTER 0x324
#define MEDIUM_LOCAL 0x400
#define MEDIUM_CODE_BYTES 0x300
#define MEDIUM_PHASE_CODE_BYTES 0x800
#define MEDIUM_PHASE_WORK_BYTES 0xc0
#define MEDIUM_END_AGE 20
#define MEDIUM_WAIT 1536
#define MEDIUM_CAUSE_TIMEOUT 1024

#define MEDIUM_PLAN_DP_END 0
#define MEDIUM_PLAN_CPU_AGE 4
#define MEDIUM_PLAN_ADDR 8
#define MEDIUM_PLAN_CAUSE 12
#define MEDIUM_CLOCK_RELEASE 0
#define MEDIUM_CLOCK_END 8
#define MEDIUM_CLOCK_TAP 16
#define MEDIUM_CLOCK_NEGATIVE 24
#define MEDIUM_CLOCK_VALUE 32
#define MEDIUM_PHASE_DELAY 36
#define MEDIUM_PHASE_MODE 40
#define MEDIUM_PHASE_BEAM 44
#define MEDIUM_PHASE_LINE 48
#define MEDIUM_PHASE_RI 56
#define MEDIUM_PHASE_BANK 64
#define MEDIUM_PHASE_POLICY 72
#define MEDIUM_PHASE_AGE 76
#define MEDIUM_PHASE_ORIGIN 80
#define MEDIUM_PHASE_INITIAL 84
#define MEDIUM_PHASE_FIRST 96
#define MEDIUM_PHASE_SHOT 112
#define MEDIUM_PHASE_VALUE 136
#define MEDIUM_PHASE_CONFIRM 140
#define MEDIUM_PHASE_GUARDED 1
#define MEDIUM_PHASE_REPEAT 2
#define MEDIUM_PHASE_SHOT_RI 3
#define MEDIUM_PHASE_SHOT_VI 4
#define MEDIUM_BANK_PERIOD 2979
#define MEDIUM_BANK_EARLY 2942
#define MEDIUM_BANK_LATE 2996

#ifndef __ASSEMBLER__
#include <stdbool.h>
struct accu_result;
struct accu_test_meta;
extern const struct accu_test_meta accu_meta_medium_preoffer;
void accu_rdp_medium_row(struct accu_result *, unsigned profile);
void accu_rdp_medium_queue(struct accu_result *, unsigned scope);
void accu_rdp_medium_third(struct accu_result *);
void accu_rdp_medium_latch(struct accu_result *);
void accu_rdp_medium_preoffer(struct accu_result *);
void accu_rdp_medium_mixed(struct accu_result *);
#endif

#endif
