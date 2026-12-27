"""Exercise the exact interval and tuple checks used by the #1457 ROM."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include <assert.h>
#include "icache/ifetch_sp_loop_timing.h"

int main(void)
{
    /* SLE1 /70 visits 223 and 311. Change total and split separately
       so neither assertion can be satisfied by checking the other. */
    assert(scs_slot_4678_timing(0, 7352, 44, 3481, 149, 2));
    assert(!scs_slot_4678_timing(0, 7355, 44, 3481, 149, 2));
    assert(!scs_slot_4678_timing(0, 7352, 44, 3480, 150, 2));
    assert(!scs_slot_4678_timing(0, 7355, 44, 3482, 150, 1));
    assert(scs_slot_4678_timing(3, 7352, 45, 3480, 150, 1));

    /* The edge precedes the terminal and padding. Both taps belong
       to a live prefix, even when the edge fell outside the padding. */
    assert(!scs_prefix_quiet(14035, 44 + 3481));
    assert(!scs_prefix_quiet(14035, 44 + 3481 + 149));
    assert(!scs_prefix_quiet(14036, 3508));
    assert(scs_prefix_quiet(14037, 3508));

    const struct ros_rates half = {{1, 2, false}, {1, 2, false}};
    const int lo = SCS_LOOP_EDGE_SLOT * SCS_RCP_SLOT_HALF;
    const int hi = lo + SCS_RCP_SLOT_HALF;
    struct local_bound marker[] = {
        {hi - 1, hi - 1, 8, false},
        {hi + 1, hi + 2, 9, true},
    };
    /* Query on the following line. The edge is hi - 1/2, so an
       outward integer projection reaches hi even though the fit does not. */
    assert(scs_fit_inside_slot(marker, 2, half, 9, lo, hi));
    marker[0].hi++;
    assert(!scs_fit_inside_slot(marker, 2, half, 9, lo, hi));
    const struct ros_rates zero = {{0, 1, false}, {0, 1, false}};
    marker[0] = (struct local_bound){hi, hi, 9, false};
    assert(!scs_fit_inside_slot(marker, 2, zero, 9, lo, hi));
    marker[0] = (struct local_bound){lo, lo, 9, false};
    assert(scs_fit_inside_slot(marker, 2, zero, 9, lo, hi));
    marker[0].lo--;
    assert(!scs_fit_inside_slot(marker, 2, zero, 9, lo, hi));
}
'''


class SpLoopTimingTest(unittest.TestCase):
    def test_production_grader_and_half_open_slot(self):
        with TemporaryDirectory() as temp:
            work = Path(temp)
            (work / "check.c").write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), str(work / "check.c"), "-o", str(work / "check")], check=True)
            subprocess.run([work / "check"], check=True)
