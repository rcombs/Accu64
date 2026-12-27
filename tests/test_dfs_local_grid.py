"""Exercise DFS1's local grid with divider drift and Count rollover."""

from collections import Counter
import sys
import unittest

from test_run_options import ROOT, run_c

sys.path.insert(0, str(ROOT / "tools"))
from check_ri_dirty_full import SHIFTED, schedule


class DfsLocalGrid(unittest.TestCase):
    def test_local_pairs_and_repeat_cuts(self):
        forward = schedule(3, 31)
        reverse = schedule(3, 32)
        self.assertEqual(reverse, list(reversed(forward)))
        self.assertEqual(len(forward), 144)
        for plan in (forward, reverse):
            for a, b in zip(plan[::2], plan[1::2], strict=True):
                self.assertEqual(a[:4] + a[5:], b[:4] + b[5:])
                self.assertEqual({a[4], b[4]}, {0, 1})
            repeats = Counter(lines for _, _, lead, lines, _, repeat in plan if lead == SHIFTED and repeat)
            self.assertEqual(repeats, {511: 8, 512: 8, 513: 8, 8192: 8})

    def test_qualified_period_envelope_and_fresh_fallback(self):
        run_c(r'''
#include "rdram/ri_dirty_full_grid.h"
#include <assert.h>

int main(void)
{
    const uint32_t zero = UINT32_MAX - 2350;
    /* #174 estimates 1971.96879–1972.02418 Count. The end
       cases below extend it by over 0.02 Count in each direction. */
    const unsigned rates[] = {1971948, 1971968, 1971989, 1972003, 1972025, 1972045};
    const unsigned poll[] = {0, 32, 96};
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; ++r) {
        for (unsigned n = 1; n <= DFS_LOCAL_PERIODS; ++n) {
            for (unsigned a = 0; a < sizeof poll / sizeof poll[0]; ++a) {
                for (unsigned b = 0; b < sizeof poll / sizeof poll[0]; ++b) {
                    uint32_t epoch = zero + poll[a];
                    const int64_t elapsed = (int64_t)n * rates[r] / 1000;
                    uint32_t anchor = zero + (uint32_t)elapsed + poll[b];
                    unsigned ordinal = (anchor - epoch + DSR_BANK_PERIOD / 2) / DSR_BANK_PERIOD;
                    assert(ordinal == n);
                    uint32_t grid = epoch + ordinal * DSR_BANK_PERIOD;
                    int64_t slip = (int64_t)n * DSR_BANK_PERIOD - elapsed;
                    assert(slip >= -40 && slip <= 40);
                    int64_t error = slip + poll[a] - poll[b];
                    const bool project = error >= -64 && error <= 64;
                    assert(dfs_grid_valid(epoch, grid, anchor, DFS_PAIR_SECOND | DFS_PAIR_GRID) == project);
                    assert(dfs_grid_valid(epoch, project ? grid : anchor, anchor,
                                          DFS_PAIR_SECOND | (project ? DFS_PAIR_GRID : 0)));
                    assert(dfs_grid_valid(0, anchor, anchor, 0));
                }
            }
        }
    }

    const uint32_t last = zero + DFS_LOCAL_PERIODS * DSR_BANK_PERIOD;
    const uint32_t over = last + 3 * DSR_BANK_PERIOD;
    const unsigned projection = DFS_PAIR_SECOND | DFS_PAIR_GRID;
    assert(dfs_grid_valid(zero, last, last + 64, projection));
    assert(dfs_grid_valid(zero, last, last - 64, projection));
    assert(!dfs_grid_valid(zero, last, last + 65, projection));
    assert(!dfs_grid_valid(zero, last, last - 65, projection));
    assert(!dfs_grid_valid(zero, over, over, projection));
    assert(!dfs_grid_valid(zero, last, last, DFS_PAIR_GRID));
    assert(!dfs_grid_valid(zero, zero, zero, projection));
    assert(dfs_grid_valid(zero, over, over, DFS_PAIR_SECOND));
    assert(!dfs_grid_valid(zero, over + 1, over, DFS_PAIR_SECOND));

    const unsigned old_span = 5928;
    const uint32_t old_grid = zero + old_span * DSR_BANK_PERIOD;
    const uint32_t old_anchor = zero + (uint32_t)((uint64_t)old_span * 1971989 / 1000);
    assert(!dsr_grid_near(old_grid, old_anchor));
    return 0;
}
''', [])
