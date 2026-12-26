#ifndef ACCU64_RI_STROBE_DRIFT_H
#define ACCU64_RI_STROBE_DRIFT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { RSA_DRIFT_SCALE = 4096, RSA_FIT_CAPACITY = 768 };

struct rsa_clock_anchor { int32_t line, lo, hi; };

/* At rate d the possible epoch is [lo - line*d, hi - line*d].
   Intervals on a line share an epoch exactly when every pair overlaps.
   Keep the inclusive integer bounds before checking the model budget. */
static inline bool rsa_drift_bounds(const struct rsa_clock_anchor *a, size_t count,
                                    int32_t *first, int32_t *last)
{
    int64_t low = INT64_MIN, high = INT64_MAX;
    for (size_t i = 0; i < count; ++i)
        for (size_t j = i + 1; j < count; ++j) {
            const int64_t span = (int64_t)a[j].line - a[i].line;
            const int64_t lower = (int64_t)a[j].lo - a[i].hi;
            const int64_t upper = (int64_t)a[j].hi - a[i].lo;
            if (span <= 0)
                return false;
            /* C truncates toward zero. Adjust only the side that needs
               rounding away from zero for this signed numerator. */
            const int64_t ceil = lower / span + (lower % span > 0);
            const int64_t floor = upper / span - (upper % span < 0);
            if (ceil > low)
                low = ceil;
            if (floor < high)
                high = floor;
        }
    if (low < -RSA_DRIFT_SCALE || high > RSA_DRIFT_SCALE ||
        low > high || high - low >= RSA_FIT_CAPACITY)
        return false;
    *first = low;
    *last = high;
    return true;
}

#endif
