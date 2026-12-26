"""Exercise the bounded DSR1 schedule under independent clock drift."""

import unittest

from check_dsr1_stream_clock import coordinates, GROUP, LEADS, MARKERS, PREFIXES
from dsr1_terminal_slots import terminal_extra
from test_run_options import run_c


class DsrClockGrid(unittest.TestCase):
    def test_last_allocating_store_cutoff(self):
        for lines, mixed, last in ((10, True, 288), (11, True, 335), (11, False, 310)):
            with self.subTest(lines=lines, mixed=mixed):
                self.assertEqual(
                    [52, 53, 54, 0, 0],
                    [terminal_extra(lines, mixed, slot) for slot in range(last - 2, last + 3)],
                )

    def test_reciprocal_pairs_and_markers(self):
        scheduled = [coordinates(slot, 15) for slot in range(GROUP)]
        self.assertEqual(list(range(MARKERS)), [m for m, _, _ in scheduled if m is not None])
        for order, reverse in ((scheduled, False), (list(reversed(scheduled)), True)):
            shots = [(plan, arm) for marker, plan, arm in order if marker is None]
            self.assertEqual(len(shots), 2 * len(LEADS) * len(PREFIXES))
            for a, b in zip(shots[::2], shots[1::2], strict=True):
                self.assertEqual(a[0], b[0])
                self.assertEqual(a[1] - b[1], len(PREFIXES) if reverse else -len(PREFIXES))
                start = order.index((None, *a))
                self.assertEqual(order[start + 1], (None, *b))

    def test_bounded_projection_and_count_wrap(self):
        run_c(r'''
#include "rdram/ri_dirty_grid.h"
#include <assert.h>

static uint32_t sample(uint32_t start, unsigned ordinal, int ppm, int poll_offset)
{
    const int64_t nominal = (int64_t)ordinal * DSR_BANK_PERIOD;
    return start + nominal + nominal * ppm / 1000000 + poll_offset;
}

/* Mirrors the nearest-opportunity calculation in the warmed sampler. */
static uint32_t grid(uint32_t start, uint32_t pre)
{
    const unsigned ordinal = (pre - start + DSR_BANK_PERIOD / 2) / DSR_BANK_PERIOD;
    return start + ordinal * DSR_BANK_PERIOD;
}

int main(void)
{
    const uint32_t start = UINT32_MAX - 280;
    const int rates[] = {0, -30, 30, -500, 500};
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; ++r) {
        const int ppm = rates[r];
        for (unsigned i = 0; i < 20000; i += 37) {
            const uint32_t epoch = sample(start, i, ppm, 3);
            assert(dsr_clock_pair_grid(epoch, epoch, epoch, true));
            for (unsigned n = 1; n <= DSR_CLOCK_PAIR_PERIODS; ++n) {
                for (int offset = -27; offset <= 33; offset += 60) {
                    const uint32_t pre = sample(start, i + n, ppm, offset);
                    const uint32_t offer = grid(epoch, pre);
                    assert(offer == epoch + n * DSR_BANK_PERIOD);
                    assert(dsr_clock_pair_grid(epoch, offer, pre, false));
                }
            }
        }
        const uint32_t far = sample(start, 6000, ppm, 0);
        if (ppm == -30 || ppm == 30)
            assert(!dsr_grid_near(grid(start, far), far));
    }
    const uint32_t offer = start + DSR_BANK_PERIOD;
    assert(dsr_clock_pair_grid(start, offer, offer + 64, false));
    assert(dsr_clock_pair_grid(start, offer, offer - 64, false));
    assert(!dsr_clock_pair_grid(start, offer, offer + 65, false));
    assert(!dsr_clock_pair_grid(start, offer, offer - 65, false));
    assert(!dsr_clock_pair_grid(start, offer + 1, offer, false));
    assert(!dsr_clock_pair_grid(start, start, start, false));
    assert(!dsr_clock_pair_grid(start, start, start + 1, true));
    assert(!dsr_clock_pair_grid(start, start + 33 * DSR_BANK_PERIOD,
                               start + 33 * DSR_BANK_PERIOD, false));
    return 0;
}
''', [])
