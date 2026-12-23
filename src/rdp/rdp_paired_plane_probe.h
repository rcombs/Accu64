#ifndef ACCU64_RDP_PAIRED_PLANE_PROBE_H
#define ACCU64_RDP_PAIRED_PLANE_PROBE_H

#define PPL_PORT          0
#define PPL_AGE           4
#define PPL_HALFWORD      8
#define PPL_RI_PRIOR     12
#define PPL_RI_EDGE      16
#define PPL_RI_LO        20
#define PPL_RI_HI        24
#define PPL_END_LO       28
#define PPL_END_HI       32
#define PPL_TAP_LO       36
#define PPL_TAP_HI       40
#define PPL_VALUE        44

#define PPL_RI_WAIT   48000
#define PPL_END_AGE      96
#define PPL_SETTLE    32768
#define PPL_LIVE_BYTES   48

#ifndef __ASSEMBLER__
#include <stdint.h>

struct ppl_sample {
    uint32_t port, age, halfword;
    uint32_t ri_prior, ri_edge, ri_lo, ri_hi;
    uint32_t end_lo, end_hi, tap_lo, tap_hi, value;
};

extern const uint32_t accu_paired_plane_code[], accu_paired_plane_read[], accu_paired_plane_end[];
#endif
#endif
