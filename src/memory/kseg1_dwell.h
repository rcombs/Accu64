#ifndef ACCU64_KSEG1_DWELL_H
#define ACCU64_KSEG1_DWELL_H

#define DWELL_PAUSE        0
#define DWELL_RI_BEFORE    4
#define DWELL_PRIME_START  8
#define DWELL_PRIME_END   12
#define DWELL_PRIME_VALUE 16
#define DWELL_GATE_START  20
#define DWELL_ADJACENT    24
#define DWELL_LOAD_START  28
#define DWELL_LOAD_END    32
#define DWELL_VALUE       36
#define DWELL_CONSUMED    40
#define DWELL_RI_DURING   44
#define DWELL_GATE_END    48
#define DWELL_RI_AFTER    52
#define DWELL_SAMPLE_BYTES 56
#define DWELL_RI_ENABLE 0x20000
#define DWELL_RI_BANK   0x10000
#define DWELL_OFF_MAX   6000
#define DWELL_CODE_BYTES 0x200

#ifndef __ASSEMBLER__
#include "accu64.h"

void accu_kseg1_dwell(struct accu_result *, uint32_t *target, uint32_t *same, uint32_t *other);
#endif
#endif
