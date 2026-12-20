#ifndef ACCU64_PROBE_TIMING_H
#define ACCU64_PROBE_TIMING_H

#include "accu64.h"
#include <stdbool.h>
#include <stdint.h>

struct signed_window { int32_t lo, hi; };

static inline bool accu_score_all_overlaps(const struct signed_window observed[], unsigned visits,
                                           struct signed_window reference)
{
    bool valid = visits != 0;
    for (unsigned i = 0; i < visits; ++i)
        valid &= accu_timing_overlaps(observed[i].lo, observed[i].hi, reference.lo, reference.hi);
    return valid;
}

/* Check whether the median can fall inside the reference bracket. For an
   even number of visits, the middle two samples bound the median. */
static inline bool accu_probe_median_overlaps(const struct signed_window observed[], unsigned visits,
                                              struct signed_window reference)
{
    unsigned early = 0, late = 0;
    for (unsigned i = 0; i < visits; ++i) {
        early += observed[i].hi < reference.lo;
        late += observed[i].lo > reference.hi;
    }
    return visits && early <= visits / 2 && late <= visits / 2;
}

/* Retain the same median-overlap decision and export its bound miss. The
 * central order statistics bracket the feasible median, including even visits. */
static inline bool accu_score_median_overlaps(const struct signed_window observed[], unsigned visits,
                                               struct signed_window reference)
{
    int32_t lower = INT32_MAX, upper = INT32_MIN;
    for (unsigned i = 0; i < visits; ++i) {
        unsigned below = 0, above = 0;
        for (unsigned j = 0; j < visits; ++j) {
            below += observed[j].hi < observed[i].hi;
            above += observed[j].lo > observed[i].lo;
        }
        if (below <= visits / 2 && observed[i].hi > upper)
            upper = observed[i].hi;
        if (above <= visits / 2 && observed[i].lo < lower)
            lower = observed[i].lo;
    }
    if (!visits)
        return false;
    accu_timing_overlaps(lower, upper, reference.lo, reference.hi);
    return accu_probe_median_overlaps(observed, visits, reference);
}

#endif
