from fractions import Fraction
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from analyze_icache_vi_release import analyze, analyze_intervals, phase_region
from check_icache_vi_rows import INTERVAL_OFFSETS


# Register-only field 66 in #2414 v4's warm/raw-9-2414.bin.
BOUNDARY_TICKS = (0, 11917, 27806, 321753, 333669, 349558, 643505, 655421, 671311)


def witness_rows(ticks):
    rows = []
    for index, (line, tick) in enumerate(zip(INTERVAL_OFFSETS, ticks, strict=True)):
        irq = 5
        cpu = 30 + (3 * tick) // 2
        count, half = divmod(cpu - 4 - irq, 2)
        rows.append(dict(index=index, n=line, stamp=[count, count + 1 + half],
                         irq=irq, irq_phase=cpu % 3, path="register",
                         passing=False, late=False, clocks=31, expected=[31]))
    return rows


class FixedPeriodTests(unittest.TestCase):
    def test_strict_period_overlap(self):
        self.assertEqual(phase_region(INTERVAL_OFFSETS, BOUNDARY_TICKS, 0)[2:], ([], True))
        impossible = (*BOUNDARY_TICKS[:-1], BOUNDARY_TICKS[-1] + 1)
        self.assertEqual(phase_region(INTERVAL_OFFSETS, impossible, 0)[2:], ([], False))
        feasible = [int(Fraction(15889 * line + 2, 4)) for line in INTERVAL_OFFSETS]
        vertices, boundary = phase_region(INTERVAL_OFFSETS, feasible, 0)[2:]
        self.assertTrue(vertices)
        self.assertFalse(boundary)

    def test_boundary_reported_in_both_formats(self):
        packet = dict(ok=True, rows=witness_rows(BOUNDARY_TICKS))
        compact = analyze(packet, INTERVAL_OFFSETS)
        self.assertEqual(compact["infeasible_arms"]["empty V"], 1)
        self.assertEqual(compact["boundary_only_arms"]["empty V"], 1)
        full = analyze_intervals(packet, 0)
        self.assertEqual(full["paths"]["register"]["infeasible_irq_fits"], 1)
        self.assertEqual(full["paths"]["register"]["boundary_only_irq_fits"], 1)
        self.assertEqual(full["witnesses"][0]["block"], 0)

    def test_positive_slack_remains_conservative(self):
        packet = dict(ok=True, rows=witness_rows(BOUNDARY_TICKS))
        slack = Fraction(1, 100)
        self.assertFalse(analyze(packet, INTERVAL_OFFSETS, slack)["infeasible_arms"])
        full = analyze_intervals(packet, slack)
        self.assertEqual(full["paths"]["register"]["infeasible_irq_fits"], 0)
        self.assertEqual(full["paths"]["register"]["boundary_only_irq_fits"], 0)
