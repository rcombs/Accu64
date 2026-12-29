#ifndef ACCU64_REFRESH_PAUSE_H
#define ACCU64_REFRESH_PAUSE_H

#include "refresh_hw.h"
#include <stdbool.h>

/* For fixtures with their own fault recovery and horizontal timing.
 * Prefer accu_refresh_pause for ordinary probes. Mask interrupts, park VI
 * and install the recovery hook before calling. The hook must restore the
 * armed word and clear it. Count runs at PClock/2 (VR4300 UM §6.3.3). */
struct refresh_pause {
    uint32_t lower, upper, opened, written;
};

static inline bool refresh_pause_video_safe(void)
{
    const uint32_t leap = refresh_read(0xa4400020u);
    return !refresh_read(0xa4400000u) && (refresh_read(0xa440001cu) & 4095) >= 1023 &&
           (leap & 4095) >= 1023 && ((leap >> 16) & 4095) >= 1023;
}

static inline bool refresh_pause_guard(volatile uint32_t *armed, struct refresh_pause *p,
                                       bool rising, bool automatic)
{
    const uintptr_t ri = 0xa4700010u;
    const uint32_t bank = 1u << 16, enable = 1u << 17;
    if (!refresh_pause_video_safe())
        return false;

    const uint32_t start = refresh_count();
    uint32_t lower = start, upper, previous = refresh_read(ri), next;
    for (;;) {
        const uint32_t before = refresh_count();
        next = refresh_read(ri);
        upper = refresh_count();
        if (upper - start > TICKS_FROM_US(200) || !(next & enable))
            return false;
        if (((next ^ previous) & bank) && (!rising || (next & bank)))
            break;
        lower = before;
        if (rising)
            previous = next;
    }

    /* Allow outstanding refresh work to finish. Even with scanout stopped
     * BANK still advances. Bound the whole path from the last old sample,
     * including any misses on exit from the poll and on arming recovery.
     * The shortest allowed line is over 970 Count. The final deadline
     * check through the posted store fits in one aligned I-cache line. */
    while (refresh_count() - upper < TICKS_FROM_US(2)) {}
    if (refresh_read(ri) != next)
        return false;
    if (automatic) {
        const uint32_t opened = refresh_count();
        if (opened - lower >= 512)
            return false;
        *p = (struct refresh_pause){lower, upper, opened, refresh_count()};
        return true;
    }
    *armed = next;
    uint32_t opened, valid, written;
    asm volatile(
        ".set push\n\t.set noreorder\n\t.balign 32\n"
        "mfc0 %0,$9\n\t"
        "subu %1,%0,%3\n\t"
        "sltiu %1,%1,512\n\t"
        "beqz %1,1f\n\t nop\n\t"
        "sw %4,0(%5)\n\t"
        "sync\n"
        "1: mfc0 %2,$9\n\t.set pop"
        : "=&r"(opened), "=&r"(valid), "=r"(written)
        : "r"(lower), "r"(next & ~enable), "r"(ri) : "memory");
    if (!valid) {
        *armed = 0;
        return false;
    }
    *p = (struct refresh_pause){lower, upper, opened, written};
    return true;
}

static inline bool refresh_pause_interior(volatile uint32_t *armed, struct refresh_pause *p)
{
    return refresh_pause_guard(armed, p, false, false);
}

#endif
