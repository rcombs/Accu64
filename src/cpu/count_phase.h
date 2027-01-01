#ifndef ACCU64_COUNT_PHASE_H
#define ACCU64_COUNT_PHASE_H

#include <stdbool.h>
#include <stdint.h>

/* Restore the two-CPU-clock residue of a Count lap before reducing the
 * phase modulo three or six. Use free-running Count for less than one lap. */
static inline unsigned accu_count_phase_unwrap(unsigned raw_phase, uint32_t stamp, uint32_t origin)
{
    return raw_phase + 2u * (stamp < origin);
}

/* Convert a phase label into the goal for a gate based on Count - origin. */
static inline unsigned accu_count_phase_relative(unsigned phase, uint32_t origin)
{
    return (phase + 6u - 2u * (origin % 3u)) % 6u;
}

/* A gate based on Count - origin has already accounted for rollover in
 * the unsigned difference. Reduce that elapsed Count directly. */
static inline unsigned accu_count_phase_elapsed(uint32_t stamp, uint32_t origin, unsigned half)
{
    return 2u * ((stamp - origin) % 3u) + half;
}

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
