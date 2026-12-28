#ifndef ACCU64_IFETCH_SP_LOOP_TIMING_H
#define ACCU64_IFETCH_SP_LOOP_TIMING_H

#include "rdram/ri_own_strobe_fit.h"

enum { SCS_LOOP_EDGE_SLOT = 4678, SCS_RCP_SLOT_HALF = 3 };
struct local_bound {
    int32_t lo, hi;
    uint32_t line;
    bool withheld;
};

/* The boundary MFC0 exposes a whole Count tick. Require its entire
   bracket to precede the earliest possible refresh. Earlier traffic
   can change the tap split even when the padding itself has no edge. */
static inline bool scs_prefix_quiet(int32_t first_edge, uint32_t tap_count)
{
    return (int64_t)first_edge > 4 * ((int64_t)tap_count + 1);
}

/* Add each candidate outside half-space to the original training
   constraints. Unlike rounding the projected endpoints, this can
   distinguish an upper bound below the slot end from a real straddle. */
static inline bool scs_fit_inside_slot(const struct local_bound *markers, unsigned count,
                                      struct ros_rates rates, unsigned line, int32_t lo, int32_t hi)
{
    struct ros_rates below = rates, above = rates;
    bool can_be_below = true, can_be_above = true;
    for (unsigned i = 0; i < count && (can_be_below || can_be_above); ++i) {
        const struct local_bound *const m = &markers[i];
        if (m->withheld)
            continue;
        if (can_be_below && m->lo != INT32_MIN)
            can_be_below = ros_limit(&below, m->lo, m->line, lo, line, true);
        if (can_be_above && m->hi != INT32_MAX)
            can_be_above = ros_limit(&above, hi, line, m->hi, m->line, false);
    }
    return !can_be_below && !can_be_above;
}

static inline bool scs_slot_4678_timing(unsigned phase, uint32_t clocks, uint32_t entry,
                                        uint32_t body, uint32_t padding, uint32_t tail)
{
    /* SLE1 #1457 /6c and /70, 32 ALU trips in IMEM at H total 4095.
       Phase zero moves one Count from padding to the body stamp. */
    const bool shifted = phase == 0;
    return (shifted || phase == 3) && clocks == 7352 && entry == (shifted ? 44u : 45u) &&
           body == (shifted ? 3481u : 3480u) && padding == (shifted ? 149u : 150u) &&
           tail == (shifted ? 2u : 1u);
}

#endif
