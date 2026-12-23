"""Exercise the production VRD1 horizontal scorer with targeted bad captures."""

import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from check_vi_aa_row import bracket


class HorizontalWindows(unittest.TestCase):
    def test_release_is_the_first_closing_stamp(self):
        edge = (50, 53)
        opening = bracket((100, 101, 104), edge)
        closing = bracket((126, 128, 129), edge, endpoint=0)
        self.assertEqual(closing, [stamp + 45 for stamp in opening])

    def test_guest_grade_distinguishes_missing_and_extra_windows(self):
        program = r'''
#include <assert.h>
#include "report.h"
enum { AA0 = 1, AA1 = 2, AA2 = 4, CLOSED_AA2 = 5, VAW_BASELINE = 44 };
#include "vi/vi_aa_row_horizontal.inc"

static void expect_phase(unsigned mode, unsigned age, unsigned phase,
                         int open_hi, unsigned clocks, unsigned flags)
{
    struct accu_result result = {0};
    accu_exact(&result, 0, 0);
    assert(vrd_grade_cut(&result, mode, age, phase, open_hi, clocks) == flags);
    assert((accu_outside(&result) != 0) == (flags != 0));
}

static void expect(unsigned mode, unsigned age, int open_hi, unsigned clocks, unsigned flags)
{
    expect_phase(mode, age, 0, open_hi, clocks, flags);
}

int main(void)
{
    /* The historical counterexample retained every beam cut and reported 44
       clocks everywhere. Each promised active window needs its own stall. */
    const unsigned modes[] = {AA0, AA1, AA2};
    for (unsigned window = 0; window < 8; ++window) {
        const unsigned center = 402 + window * 123;
        for (unsigned phase = 0; phase <= 3; phase += 3) {
            for (unsigned i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
                const unsigned mode = modes[i];
                const unsigned age = center + vrd_interior_cut(mode, window, phase);
                const unsigned flags = (mode == AA2 && window % 2) ? 0 : VRD_MISSED_WINDOW;
                expect_phase(mode, age, phase, 2 * age + 2, 44, flags);
            }
        }
        if (window % 2)
            expect(AA2, center - 2, 2 * center - 4, 57, VRD_EXTRA_WINDOW);
        expect(CLOSED_AA2, center, 2 * center, 44, 0);
    }

    /* Plausible latency alone cannot pass a stalled return that closes
       outside the beam-relative release window. The boundary can be quiet. */
    expect(AA0, 400, 802, 44, 0);
    expect(AA0, 400, 802, 75, 0);
    expect(AA0, 402, 804, 69, 0);
    expect(AA0, 402, 804, 50, VRD_BAD_PLATEAU);
    expect(AA0, 1263, 2528, 44, 0);
    expect(AA1, 527, 1058, 44, 0);
    expect(AA2, 1140, 2281, 44, 0);
    expect_phase(AA1, 402, 3, 809, 44, 0);
    expect_phase(AA1, 401, 3, 807, 44, VRD_MISSED_WINDOW);
    expect_phase(AA1, 401, 3, 807, 50, 0);
    expect_phase(AA2, 404, 0, 812, 44, 0);
    expect_phase(AA2, 402, 0, 806, 44, VRD_MISSED_WINDOW);
    expect(AA1, 402, 806, 58, VRD_BAD_PLATEAU);
    expect(AA2, 414, 830, 45, VRD_EXTRA_WINDOW);
    expect(CLOSED_AA2, 402, 804, 43, VRD_BAD_PLATEAU);
}
'''
        with TemporaryDirectory() as work:
            path = Path(work)
            (path / "main.c").write_text(program)
            subprocess.run(
                [os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I", ROOT / "src", ROOT / "src/report.c", path / "main.c", "-o", path / "grade"],
                check=True,
            )
            subprocess.run([path / "grade"], check=True)
