#ifndef ACCU64_VI_CLOCK_RATIO_H
#define ACCU64_VI_CLOCK_RATIO_H

#include "test_policy.h"

enum { CLOCK_NTSC_HZ = 48681818, CLOCK_PAL_HZ = 49656530 };

/* Progressive, both LEAP halves equal H_SYNC. See docs/vi-fetch-timing.md
 * and VR4300 User's Manual §6.3.3. Count runs at half the CPU clock.
 * The result words encode signed parts per billion, displayed as ppm. */
static const struct accu_detail clock_detail = {"CPU/VI ppm", ACCU_DETAIL_SIGNED_MILLI};

static inline void clock_ratio(struct accu_result *out, uint32_t vi_hz, unsigned fields,
                               uint32_t lo, uint32_t hi)
{
    /* Cancel 125000 from both 46875000 and 10^9 before multiplying.
     * Even the sum of two 24-bit spans times CLOCK_PAL_HZ * 4000 fits in u64.
     * Round the midpoint to nearest and the endpoints outwards. */
    if ((vi_hz != CLOCK_NTSC_HZ && vi_hz != CLOCK_PAL_HZ) || !fields || lo > hi || hi >= (1u << 24)) {
        accu_exact(out, 1, 0);
        return;
    }
    const uint64_t denominator = fields * 263ull * 3094 * 375;
    const uint64_t scale = vi_hz * 4000ull;
    const uint64_t low = 2 * lo * scale / denominator;
    const uint64_t mid = ((lo + hi) * scale + denominator / 2) / denominator;
    const uint64_t high = (2 * hi * scale + denominator - 1) / denominator;
    const uint32_t nominal = 1000000000;
    if (high > nominal + INT32_MAX) {
        accu_exact(out, 2, 0);
        return;
    }
    *out = (struct accu_result){ACCU_OBSERVED, mid - nominal, low - nominal, high - nominal};
}

#endif
