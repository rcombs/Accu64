#ifndef MI_BRANCH_EXL_LAYOUT_H
#define MI_BRANCH_EXL_LAYOUT_H

#define IRQ 0
#define SYSCALL_DIRECT 1
#define SYSCALL_DELAY 2
#define ANCHOR 96
#define TARGETS 16
#define SHIFTS 8
#define TIMEOUT_COUNT 150000

#define ENTRY_COUNT 0
#define ENTRY_CAUSE 4
#define ENTRY_EPC 8
#define ENTRY_STATUS 12
#define ENTRY_MI_LO 16
#define ENTRY_MI_HI 20
#define ENTRY_MI 24
#define ENTRY_BEAM 28
#define ENTRY_BYTES 32

#define ARM_KIND 0
#define ARM_LINE 4
#define ARM_SHIFT 8
#define ARM_LO 12
#define ARM_HI 16
#define ARM_VI 20
#define ARM_MI 24
#define ARM_CAUSE 28
#define ARM_COMPARE 32
#define ARM_ENABLE 36
#define ARM_OUTER 40
#define ARM_NESTED 72
#define ARM_ACK 104
#define ARM_RETURN 108
#define ARM_RETURN_STATUS 112
#define ARM_BYTES 116

#endif
