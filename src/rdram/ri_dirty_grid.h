#ifndef ACCU64_RI_DIRTY_GRID_H
#define ACCU64_RI_DIRTY_GRID_H

#include "ri_dirty_restart_layout.h"

#include <stdbool.h>
#include <stdint.h>

enum { DSR_GRID_WINDOW = 64, DSR_CLOCK_PAIR_PERIODS = 32 };

/* Count wraps modulo 2^32. Keep the original symmetric launch guard
   independently of how the scheduling reference is chosen. */
static inline bool dsr_grid_near(uint32_t grid, uint32_t pre)
{
    return grid - pre + DSR_GRID_WINDOW <= 2 * DSR_GRID_WINDOW;
}

static inline bool dsr_clock_pair_grid(uint32_t origin, uint32_t grid, uint32_t pre, bool first)
{
    if (first)
        return grid == origin && grid == pre;
    const uint32_t distance = grid - origin;
    /* Project only across the two neighbor shots, at most 32 periods.
       Even 500 ppm of rate error contributes less than 32 Count here. */
    return distance != 0 && distance <= DSR_CLOCK_PAIR_PERIODS * DSR_BANK_PERIOD &&
           distance % DSR_BANK_PERIOD == 0 && dsr_grid_near(grid, pre);
}

#endif
