#ifndef ACCU64_RCP_COMMAND_SPACING_LAYOUT_H
#define ACCU64_RCP_COMMAND_SPACING_LAYOUT_H

#define RCS_CPU             0x801a6000
#define RCS_PAD             192
#define RCS_LATE_PAD         96
#define RCS_EDGE            0
#define RCS_RI              8
#define RCS_PRIME           16
#define RCS_RELEASE         28
#define RCS_RELEASED        40
#define RCS_ACCESS          44
#define RCS_VALUE           68
#define RCS_IRQ             72
#define RCS_ORIGIN          80
#define RCS_ADVANCE         84
#define RCS_SAVE            96

#define RCS_IMEM            0x180
#define RCS_OFFER           100
#define RCS_RUN             224
#define RCS_LOCAL           0x200
#define RCS_LENGTH          0x100
#define RCS_END             0x104
#define RCS_OBSERVED        0x108
#define RCS_RSP_SAVE        0x110
#define RCS_UNTAPPED        0x39bc

#ifndef __ASSEMBLER__
#include <stdint.h>

struct rcs_clock {
    uint32_t edge[2], ri[2], prime[3], release[3], released, access[6], value, irq[2];
};

struct rcs_live {
    struct rcs_clock clock;
    uint32_t origin, advance;
    _Alignas(16) uint64_t save[8];
};

extern const uint32_t rcs_cpu[], rcs_cpu_end[], rcs_cpu_load[], rcs_cpu_release[], rcs_cpu_seed[];
typedef unsigned rcs_runner(struct rcs_live *, uintptr_t, uintptr_t, unsigned);
#endif

#endif
