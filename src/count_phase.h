#ifndef ACCU64_COUNT_PHASE_H
#define ACCU64_COUNT_PHASE_H

#include <stdbool.h>
#include <stdint.h>

/* Count reads spaced 3/5 CPU cycles before the window and 3/3 afterward.
 * Unsigned differences handle Count wrap. Reject inconsistent timestamp
 * spacing instead of manufacturing a sub-Count measurement. */
static inline bool accu_count_phase_cycles(const volatile uint32_t s[6], uint32_t *cycles)
{
    uint32_t a = s[1] - s[0], b = s[2] - s[1];
    uint32_t c = s[4] - s[3], d = s[5] - s[4];
    if (a < 1 || a > 2 || b < 2 || b > 3 || a + b != 4 ||
        c < 1 || c > 2 || d < 1 || d > 2 || c + d != 3)
        return false;
    uint32_t elapsed = s[3] - s[2];
    int64_t value = 2 * (int64_t)elapsed + c - a;
    if (value <= 0 || value > UINT32_MAX)
        return false;
    *cycles = (uint32_t)value;
    return true;
}

#endif
