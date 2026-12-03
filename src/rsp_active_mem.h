#ifndef ACCU64_RSP_ACTIVE_MEM_H
#define ACCU64_RSP_ACTIVE_MEM_H

#include <stdint.h>

enum { RSP_ACTIVE_SHORT = 282, RSP_ACTIVE_LONG, RSP_ACTIVE_BOUNDARY, RSP_ACTIVE_SAMPLES = 48 };

struct rsp_active_sample {
    uint32_t busy_before, dram_before, mem, dram_after, busy_after;
};

struct rsp_active_trace {
    uint32_t source, length;
    unsigned busy, qualifying, matching;
    struct rsp_active_sample samples[RSP_ACTIVE_SAMPLES];
};

const struct rsp_active_trace *accu_rsp_active_trace(unsigned id);

#endif
