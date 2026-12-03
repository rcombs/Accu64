#ifndef ACCU64_RSP_ACTIVE_MEM_H
#define ACCU64_RSP_ACTIVE_MEM_H

#include <stdint.h>

enum { RSP_ACTIVE_SHORT = 282, RSP_ACTIVE_LONG, RSP_ACTIVE_BOUNDARY, RSP_ACTIVE_SAMPLES = 48 };

struct rsp_active_sample {
    uint32_t busy_before, dram_before, mem, dram_after, busy_after;
};

struct rsp_active_trace {
    uint32_t source, length;
    uint32_t prior_dram, rsp_staged_dram, readback_count;
    unsigned busy, qualifying, matching;
    unsigned base_reads, progress_reads, page_reads;
    struct rsp_active_sample samples[RSP_ACTIVE_SAMPLES];
};

const struct rsp_active_trace *accu_rsp_active_trace(unsigned id);

#endif
