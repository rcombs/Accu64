#ifndef ACCU64_RESET_TIMING_TRAIN_H
#define ACCU64_RESET_TIMING_TRAIN_H

#include <stdbool.h>
#include <stdint.h>

#include "reset_timing_layout.h"

struct rit_timer_trace {
    uint64_t close[RIT_TIMER_TAPS], residues[3];
    uint32_t start, min_gap, max_gap, min_offer, max_offer, integrity, reads, release;
};

static const uint8_t rit_timer_indices[RIT_TIMER_TAPS] = {0, 7, 15, 31, 47, 63, 79, 95};

static bool rit_timer_origin_ok(const struct rit_timer_trace *t, unsigned idle)
{
    const uint32_t start_to_offer = (uint32_t)t->close[0] - (t->close[0] >> 48) - t->start;
    return start_to_offer - idle >= RIT_TIMER_ORIGIN_MIN_COUNT &&
           start_to_offer - idle <= RIT_TIMER_ORIGIN_MAX_COUNT;
}

static bool rit_timer_trace_ok(const struct rit_timer_trace *t, unsigned floor, bool sham, bool settled_grid,
                               unsigned release_age)
{
    const unsigned word = 2 * RIT_CADENCE_PERIOD;
    const unsigned skew = settled_grid ? RIT_TIMER_SETTLED_SKEW : 0;
    const unsigned offer_bound = settled_grid ? RIT_TIMER_SETTLED_MAX_OFFER : RIT_TIMER_MAX_OFFER;
    const unsigned errors = settled_grid ? t->integrity & 0xff0000ffu : t->integrity;
    const unsigned rounding = settled_grid ? word / 2 : 0;
    const unsigned min_words = (t->min_gap + rounding) / word;
    const unsigned max_words = (t->max_gap + rounding) / word;
    const uint32_t release = t->release - t->start;
    if (release < release_age || release > release_age + 8 ||
        errors || t->reads != RIT_CADENCE_LONG_READS ||
        !t->min_offer || t->min_offer > t->max_offer || t->max_offer > offer_bound ||
        !t->min_gap || t->min_gap > t->max_gap || t->max_gap >= 2 * release ||
        (sham ? t->max_gap > 2 * t->max_offer + 16 :
                min_words < floor ||
                (t->min_gap + 2 * skew < min_words * word || t->min_gap > min_words * word + 2 * skew) ||
                (t->max_gap + 2 * skew < max_words * word || t->max_gap > max_words * word + 2 * skew)))
        return false;
    if (settled_grid) {
        const unsigned index = (t->integrity >> 8) & 255;
        const unsigned biased = (t->integrity >> 16) & 255;
        if (index ? (index >= RIT_CADENCE_LONG_READS || biased == word / 2 ||
                     biased + 2 * skew < word / 2 || biased > word / 2 + 2 * skew) : biased != 0)
            return false;
    }

    const bool full_vector = !sham && max_words - min_words < 4;
    uint32_t previous = 0;
    uint32_t first = 0;
    unsigned expanded = 0;
    for (unsigned i = 0; i < RIT_TIMER_TAPS; ++i) {
        const uint64_t packed = t->close[i];
        const unsigned delta = (packed >> 32) & 255;
        const uint32_t age = (uint32_t)packed - t->start;
        if (delta < 1 || delta > 2 || ((packed >> 40) & 255) != 3 || age >= release ||
            (i ? packed >> 48 != 0 : !(packed >> 48) || packed >> 48 >= age))
            return false;
        const uint32_t clock = 2 * age + delta - 1;
        if (!i) {
            first = clock;
        } else {
            const unsigned gaps = rit_timer_indices[i] - rit_timer_indices[i - 1];
            const uint32_t clocks = clock - previous;
            if (clock <= previous || (sham && (clocks < gaps * t->min_gap || clocks > gaps * t->max_gap)) ||
                (!sham && (clocks + 2 * skew < gaps * min_words * word || clocks > gaps * max_words * word + 2 * skew ||
                           (clock - first + skew) % word > 2 * skew)))
                return false;
            if (full_vector) {
                for (unsigned gap = rit_timer_indices[i - 1]; gap < rit_timer_indices[i]; ++gap) {
                    const unsigned residue = (t->residues[gap / 32] >> (2 * (gap % 32))) & 3;
                    const unsigned span = min_words + ((residue - min_words) & 3);
                    if (span > max_words)
                        return false;
                    expanded += span * word;
                }
                if (clock - first + skew < expanded || clock - first > expanded + skew)
                    return false;
            }
        }
        previous = clock;
    }
    return true;
}

#endif
