#ifndef ACCU64_PIF_ZERO_FETCH_TRACE_H
#define ACCU64_PIF_ZERO_FETCH_TRACE_H

#include "refresh.h"

struct pzf_trace {
    uint32_t pre_status, pre_mi, quiet, bank[2];
    uint32_t anchor_open[3], anchor_close[3], anchor_value;
    uint32_t open[3], close[3], witness[2], post_status, post_mi, post_count, extra_clock;
    struct accu_refresh_edge line;
    uint32_t line_lead;
};


#endif
