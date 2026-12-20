"""Check the absolute and paired timing observations independently."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_rdp_vi_wrap as wrap


def capture(terminal_shift=0):
    rows = []
    for visit in range(1, wrap.VISITS + 1):
        for layout in wrap.LAYOUTS:
            for wide, half in wrap.TEXTURE_WIDTH_PAIRS:
                for work, count in ((wide, 150_000), (half, 100_000)):
                    rows.append(dict(visit=visit, layout=layout, workload=work, visible=False,
                                     epoch=100, align_lo=80,
                                     writes={n: [t, t + 5] for n, t in wrap.WRITES.items()},
                                     timing={"terminal": [count + terminal_shift, count + terminal_shift + 300]}))
    packet = dict(version=2, upper=0x200000, lower=0x100000, upper_bytes=4096, lower_bytes=4096,
                  color=0x300000, depth=0x310000, texture=0x320000, vi=[0] * 14)
    return packet | {"trials": rows}


class BlankTerminalTests(unittest.TestCase):
    def test_one_bad_visit_fails_absolute_and_paired_bounds(self):
        subject = capture()
        subject["trials"][0]["timing"]["terminal"] = [135_000, 135_300]
        _, errors = wrap.blank_terminal_comparison(subject, [capture()])
        self.assertEqual(len(errors), 2)
        self.assertTrue(all("visit 1 " in error for error in errors))

    def test_shared_early_shift_fails_absolute_bands_even_when_width_delta_matches(self):
        checks, errors = wrap.blank_terminal_comparison(capture(-15_000), [capture()])
        self.assertEqual(len(checks), 12)
        self.assertEqual(len(errors), 8 * wrap.VISITS)
        for check in checks:
            if len(check["workloads"]) == 1:
                self.assertEqual(check["signed_count"], [-15_300, -14_700])
            else:
                self.assertEqual(check["signed_count"], [-600, 600])

    def test_unmatched_offer_does_not_qualify_as_a_timing_match(self):
        subject = capture()
        row = subject["trials"][0]
        row["writes"]["next_end"] = [wrap.WRITES["next_end"] + 50, wrap.WRITES["next_end"] + 55]
        checks, errors = wrap.blank_terminal_comparison(subject, [capture()])
        self.assertEqual(errors, [
            "linear 0e_wide blank terminal: visit 1 has no phase-matched reference",
            "linear 0e_wide minus 0e_short blank terminal: visit 1 has no phase-matched reference",
        ])
        self.assertEqual(checks[0]["visits"][0]["reference_matches"], [])
