#ifndef ACCU64_SP_RETURN_STREAM_CROSS_TRACE_H
#define ACCU64_SP_RETURN_STREAM_CROSS_TRACE_H

#include "cpu/count_phase.h"
#include "sp_return_stream_cross_layout.h"

struct src_trace {
    uint32_t origin, stamp[6], edge[2], ri[2], ri_stamp, loaded, result, alu, marker, done;
};

static inline bool src_phase_valid(const struct src_trace *t, unsigned phase, uint32_t *clocks)
{
    /* For the standard RI configuration, BANK edges repeat about every 2979 Count. */
    const uint32_t age = t->stamp[2] - t->edge[1];
    return t->done && accu_count_phase_cycles(t->stamp, clocks) &&
           accu_count_phase_elapsed(t->stamp[2], t->origin, t->stamp[1] - t->stamp[0] - 1) == phase &&
           t->edge[1] - t->edge[0] <= 96 && age >= SRC_LEAD && age <= SRC_LEAD + 96 &&
           t->ri_stamp - t->edge[0] < 2400 && t->ri[0] == 0x007f3634u && t->ri[1] == t->ri[0];
}

#endif
