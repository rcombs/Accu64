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

static bool rit_timer_trace_ok(const struct rit_timer_trace *t, unsigned floor, bool sham)
{
    const unsigned word = 2 * RIT_CADENCE_PERIOD;
    const uint32_t release = t->release - t->start;
    if (release < RIT_CADENCE_LONG_AGE || release > RIT_CADENCE_LONG_AGE + 8 ||
        t->integrity || t->reads != RIT_CADENCE_LONG_READS ||
        !t->min_offer || t->min_offer > t->max_offer || t->max_offer > RIT_TIMER_MAX_OFFER ||
        !t->min_gap || t->min_gap > t->max_gap || t->max_gap >= 2 * release ||
        (sham ? t->max_gap > 2 * t->max_offer + 16 :
                t->min_gap < floor * word || t->min_gap % word || t->max_gap % word))
        return false;

    const bool full_vector = !sham && t->max_gap - t->min_gap < 4 * word;
    uint32_t previous = 0;
    for (unsigned i = 0; i < RIT_TIMER_TAPS; ++i) {
        const uint64_t packed = t->close[i];
        const unsigned delta = (packed >> 32) & 255;
        const uint32_t age = (uint32_t)packed - t->start;
        if (delta < 1 || delta > 2 || ((packed >> 40) & 255) != 3 || age >= release ||
            (i ? packed >> 48 != 0 : !(packed >> 48) || packed >> 48 >= age))
            return false;
        const uint32_t clock = 2 * age + delta - 1;
        if (i) {
            const unsigned gaps = rit_timer_indices[i] - rit_timer_indices[i - 1];
            const uint32_t clocks = clock - previous;
            if (clock <= previous || clocks < gaps * t->min_gap || clocks > gaps * t->max_gap ||
                (!sham && clocks % word))
                return false;
            if (full_vector) {
                unsigned expanded = 0;
                for (unsigned gap = rit_timer_indices[i - 1]; gap < rit_timer_indices[i]; ++gap) {
                    const unsigned residue = (t->residues[gap / 32] >> (2 * (gap % 32))) & 3;
                    const unsigned min_words = t->min_gap / word;
                    const unsigned span = min_words + ((residue - min_words) & 3);
                    if (span * word > t->max_gap)
                        return false;
                    expanded += span * word;
                }
                if (expanded != clocks)
                    return false;
            }
        }
        previous = clock;
    }
    return true;
}

#endif
