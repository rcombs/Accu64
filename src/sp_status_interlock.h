#ifndef ACCU64_SP_STATUS_INTERLOCK_H
#define ACCU64_SP_STATUS_INTERLOCK_H

#include "sp_retire_observer.h"

#define IL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.16.sp_interlock")))
#define IL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.16.sp_interlock")))

enum {
    IL_ADJACENT, IL_SPACED_NOP, IL_SPACED_SIG0, IL_ADMISSIONS,
    IL_LOCAL = 0, IL_MARKER, IL_CPU_WORD, IL_CPU_SHAM, IL_CPU_STATUS,
    IL_ORDERS = 5,
};

struct il_arm {
    uint32_t admission, before_status, kind, observer, slot, cpu_cut;
};
struct il_row {
    struct retire_row raw;
    struct il_arm key;
    struct retire_span marker_last_negative;
};
struct il_packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t offer_pc, sample_pc, destination, line, cpu_pc;
    struct il_row rows[];
};

static inline void il_stage_offer(volatile uint32_t *offer, unsigned admission,
                                  uint32_t address, uint32_t sig0)
{
    offer[-2] = admission == IL_ADJACENT ? 0 : address;
    offer[-1] = admission == IL_ADJACENT ? address : admission == IL_SPACED_SIG0 ? sig0 : 0;
}

static inline unsigned il_slot(unsigned index, unsigned first, unsigned last, unsigned settled)
{
    if (!index)
        return RETIRE_EARLY;
    if (index > last - first + 1)
        return settled;
    return first + index - 1;
}

#endif
