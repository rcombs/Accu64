#ifndef ACCU64_RDP_OVERLAP_PROBE_H
#define ACCU64_RDP_OVERLAP_PROBE_H

#define OVERLAP_PORT       0
#define OVERLAP_AGE        4
#define OVERLAP_TAG        8
#define OVERLAP_OPERATION 12
#define OVERLAP_BEAM      16
#define OVERLAP_BEAM_LO   20
#define OVERLAP_BEAM_HI   24
#define OVERLAP_RI_BEFORE 28
#define OVERLAP_RI_EDGE   32
#define OVERLAP_RI_LO     36
#define OVERLAP_RI_HI     40
#define OVERLAP_END_LO    44
#define OVERLAP_END_HI    48
#define OVERLAP_TAP_LO    52
#define OVERLAP_TAP_HI    56
#define OVERLAP_VALUE     60
#define OVERLAP_STOP_HI   64

#define OVERLAP_LINE      192
#define OVERLAP_LINE_WAIT 2000000
#define OVERLAP_RI_WAIT   48000
#define OVERLAP_BEAM_HOLD 12288
#define OVERLAP_END_AGE   96
#define OVERLAP_DRAIN_AGE 65536
#define OVERLAP_READ      0
#define OVERLAP_STORE     1
#define OVERLAP_DRY       2

#ifndef __ASSEMBLER__
#include <stdint.h>

struct overlap_sample {
    uint32_t port, age, tag, operation;
    uint32_t beam, beam_lo, beam_hi, ri_before, ri_edge, ri_lo, ri_hi;
    uint32_t end_lo, end_hi, tap_lo, tap_hi, value, stop_hi;
};

extern const uint32_t accu_rdp_overlap_code[], accu_rdp_overlap_end[];
#endif
#endif
