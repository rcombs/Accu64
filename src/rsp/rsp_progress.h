#ifndef ACCU64_RSP_PROGRESS_H
#define ACCU64_RSP_PROGRESS_H

#include <stdbool.h>
#include <stdint.h>

enum { RSP_PROGRESS_DMEM = 277, RSP_PROGRESS_IMEM = 278, RSP_PROGRESS_SAMPLES = 5 };

struct rsp_progress_sample {
    uint32_t count_before, count_after;
    uint32_t status_before, status_after;
    uint32_t dram_before, dram_after;
    uint32_t mem;
};

struct rsp_progress_trace {
    uint32_t source;
    unsigned count;
    struct rsp_progress_sample samples[RSP_PROGRESS_SAMPLES];
    bool have_marker;
    uint32_t marker, marker_status_before, marker_status_after;
};

const struct rsp_progress_trace *accu_rsp_progress_trace(unsigned id);

#endif
