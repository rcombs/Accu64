"""A single missed read must fail even when the sweep median is ideal."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_ai_read_clock as ai
import check_vi_read_clock as vi


class ReadClockTests(unittest.TestCase):
    def test_ai_one_late_status(self):
        rows = [dict(alu=dict(through_read=1), minus_alu={
            arm: dict(through_read=10) for arm in ai.ARMS[1:]
        }) for _ in range(32)]
        data = dict(visits=[dict(active=dict(rows=rows))])
        ai.check_timing(data)
        rows[15]["minus_alu"]["ai_status"]["through_read"] = 12
        with self.assertRaisesRegex(ValueError, "trial 16, ai_status"):
            ai.check_timing(data)

    def test_vi_one_early_consumer(self):
        trials = [{schedule: dict(minus_alu={
            arm: dict(to_middle=cost, through_consumer=cost)
            for arm, cost in zip(vi.ARMS[1:], (10, 10, 21), strict=True)
        }) for schedule in vi.SCHEDULES} for _ in range(32)]
        data = dict(modes=dict(closed=dict(registers=dict(VI_WIDTH=trials))))
        self.assertEqual(vi.check_timing(data), [])
        trials[0]["adjacent"]["minus_alu"]["two-reads"]["through_consumer"] = 20
        errors = vi.check_timing(data)
        self.assertEqual(len(errors), 1)
        self.assertIn("two-reads through_consumer trial 1", errors[0])
