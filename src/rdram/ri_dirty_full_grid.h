#ifndef ACCU64_RI_DIRTY_FULL_GRID_H
#define ACCU64_RI_DIRTY_FULL_GRID_H

#include "ri_dirty_full_layout.h"
#include "ri_dirty_grid.h"

_Static_assert(DFS_LOCAL_WINDOW == DSR_GRID_WINDOW, "DFS1 retains the original grid guard");

static inline bool dfs_grid_valid(uint32_t epoch, uint32_t grid, uint32_t anchor, unsigned options)
{
    if (!(options & DFS_PAIR_GRID))
        return grid == anchor;
    const uint32_t distance = grid - epoch;
    return (options & DFS_PAIR_SECOND) && distance &&
           distance <= DFS_LOCAL_PERIODS * DSR_BANK_PERIOD &&
           distance % DSR_BANK_PERIOD == 0 && dsr_grid_near(grid, anchor);
}

#endif
