#ifndef ACCU_RDP_TRIANGLE_PIPELINE_SAMPLE_H
#define ACCU_RDP_TRIANGLE_PIPELINE_SAMPLE_H

#include <stdint.h>
#include "rdp_triangle_pipeline_layout.h"

struct pipe_read { uint32_t lo, hi, value; };
struct pipe_cut {
    struct pipe_read last, first;
    uint32_t gate, target;
};
struct pipe_sample {
    uint32_t start, end, port, mask, target[TP_CUTS], targets;
    uint32_t previous, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct pipe_read first;
    uint32_t polls, seen, beam_end_lo, beam_end, beam_end_hi;
    uint32_t endpoint_end, endpoint_status, endpoint_close;
    struct pipe_cut cuts[TP_CUTS];
};
#endif
