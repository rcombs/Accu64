#ifndef ACCU64_IFETCH_COUNT_CONSECUTIVE_GRADE_H
#define ACCU64_IFETCH_COUNT_CONSECUTIVE_GRADE_H

#include <stdbool.h>
#include <stdint.h>

struct ccr_timing {
    uint32_t prior[2], returned[4], close_clocks;
};

static inline struct ccr_timing ccr_expected(bool writes_count, unsigned phase, unsigned gap)
{
    /* VR4300 UM §§6.3.3–4. Count advances every two CPU clocks.
       Each additional halted-SP fetch slot adds 30 CPU clocks.
       Only the first adjacent return sees the written value directly.
       The subsequent reads and the closing half have separate checks. */
    static const uint8_t before[] = {44, 46, 45, 45, 45, 45};
    static const uint16_t close[] = {362, 364, 363};
    const unsigned spacing = 15 * gap;
    const unsigned epoch = writes_count ? 0 : before[phase] + 60;
    const unsigned tail = epoch + spacing;
    const unsigned first = writes_count && gap ? tail - 1 : tail;
    const unsigned post_first = writes_count ? tail + 14 : tail + 15;
    return (struct ccr_timing){
        .prior = {before[phase], before[phase] + 30},
        .returned = {first, post_first, post_first + 15, post_first + 60},
        .close_clocks = (writes_count ? 152 : close[phase % 3]) + 30 * gap,
    };
}

#endif
