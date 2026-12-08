#ifndef ACCU64_PROBE_TIMING_H
#define ACCU64_PROBE_TIMING_H

#include <stdbool.h>
#include <stdint.h>

struct signed_window { int32_t lo, hi; };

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

#endif
