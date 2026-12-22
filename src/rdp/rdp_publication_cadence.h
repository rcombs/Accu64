#ifndef ACCU64_RDP_PUBLICATION_CADENCE_H
#define ACCU64_RDP_PUBLICATION_CADENCE_H

#define CADENCE_CODE       0x801a8000
#define CADENCE_CODE_BYTES 512
#define CADENCE_LIMIT      18000000
#define CADENCE_OR         0x00e05025

#ifndef __ASSEMBLER__
#include <stdint.h>

struct cadence_reads {
    uint32_t first, polls, lo, hi, value, mi_before, mi_after, current, cursor_hi;
    uint32_t mi_clear, cursor_negative, cursor_positive, data_negative, data_positive, changes;
};

struct cadence_run {
    uint32_t epoch, first, period, operand, sentinel, end;
    struct cadence_reads reads;
};

extern const uint32_t accu_cadence_poll[], accu_cadence_poll_end[], accu_cadence_access[];
#endif
#endif
