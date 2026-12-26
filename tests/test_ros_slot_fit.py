"""The six-slot fit keeps joint timing/value constraints and exact endpoints."""

from fractions import Fraction
import unittest

from ros_slot_fit import add_bound, compatible_slots, find_witness
from test_run_options import run_c


class SixSlotFit(unittest.TestCase):
    def test_timing_and_bank_value_use_the_same_slot(self):
        self.assertEqual(compatible_slots(0, 3, False), [(-9, 0)])
        self.assertEqual(compatible_slots(0, 3, True), [(3, 6)])
        self.assertEqual(compatible_slots(0, 5, False), [])
        self.assertEqual(compatible_slots(1, 4, True), [(0, 3)])
        self.assertEqual(compatible_slots(2, 0, True), [(9, None)])

    def test_strict_rate_boundary_and_disjoint_windows(self):
        rates = add_bound((None, None), (1, 10), (0, 5), False)
        self.assertEqual(rates, ((Fraction(5), False), None))
        self.assertIsNone(add_bound(rates, (0, 5), (1, 10), True))
        fixed = ((Fraction(0), False), (Fraction(0), False))
        options = [[((0, -10), (0, 10))],
                   [((0, 9), None), (None, (0, -9))],
                   [((0, -16), (0, -7)), ((0, -22), (0, -19))]]
        self.assertEqual(find_witness(options, fixed), (0, Fraction(-19, 2)))

    def test_cartridge_solver_keeps_strict_inequalities(self):
        run_c(r'''
#include <assert.h>
#include "rdram/ri_own_strobe_fit.h"

int main(void)
{
    struct ros_span spans[2];
    assert(ros_spans(spans, 0, 3, true, false, false) == 1);
    assert(spans[0].lo == -9 && spans[0].hi == 0);
    assert(ros_spans(spans, 0, 3, true, true, false) == 1);
    assert(spans[0].lo == 3 && spans[0].hi == 6);
    assert(ros_spans(spans, 0, 5, true, false, false) == 0);
    assert(ros_spans(spans, 1, 4, true, true, false) == 1);
    assert(spans[0].lo == 0 && spans[0].hi == 3);
    assert(ros_spans(spans, 2, 0, true, true, false) == 1);
    assert(spans[0].lo == 9 && spans[0].hi == ROS_FUTURE);

    struct ros_rates rates = {0};
    assert(ros_limit(&rates, 10, 1, 5, 0, false));
    assert(!ros_limit(&rates, 5, 0, 10, 1, true));
    const struct ros_rates fixed = {{0, 1, false}, {0, 1, false}};
    struct ros_constraint rows[] = {
        {.stamp = 0, .options = 1, .span = {{-10, 10}}},
        {.stamp = 0, .options = 2, .span = {{ROS_PAST, -9}, {9, ROS_FUTURE}}},
        {.stamp = -16, .options = 2, .span = {{-9, 0}, {3, 6}}},
    };
    assert(ros_feasible(rows, 1, 3, fixed));
    assert(rows[1].chosen == 1 && rows[2].chosen == 0);

    rows[2].stamp = -19;
    assert(!ros_feasible(rows, 1, 3, fixed));
    const struct ros_constraint lo = {.stamp = -9, .span = {{ROS_PAST, -9}}};
    const struct ros_constraint hi = {.stamp = 0, .span = {{0, ROS_FUTURE}}};
    rates = fixed;
    assert(!ros_add_constraint(&rates, &lo, 1, &hi));
    return 0;
}
''', [])
