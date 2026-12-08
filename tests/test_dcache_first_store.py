import unittest

from tools.check_dcache_first_store import CASES, contrasts, timing_issues


def synthetic(tail_delay, maximum):
    rows = []
    for visit, mode, state, deadline in CASES:
        first = 1 if state == "warm" else 24
        if mode != "closed" and state != "warm" and deadline == tail_delay:
            first = maximum if mode == "later" else 29
        rows.append(dict(visit=visit, mode=mode, state=state, deadline=deadline,
                         opening=[deadline + 10, deadline + 20], first_store=first))
    return dict(rows=rows)


class FirstStoreDistributionTests(unittest.TestCase):
    def test_tails_can_move_between_phases_and_boots(self):
        a, b = synthetic(392, 42), synthetic(472, 52)
        self.assertEqual(timing_issues(a, [a, b]), [])
        self.assertEqual(timing_issues(b, [a, b]), [])
        self.assertNotEqual(contrasts(a)["later-minus-nominal/dirty/392"],
                            contrasts(b)["later-minus-nominal/dirty/392"])

    def test_visible_tail_needs_an_overlapping_closed_opening(self):
        report = synthetic(392, 42)
        for row in report["rows"]:
            if row["mode"] == "closed":
                row["opening"] = [row["deadline"] + 40, row["deadline"] + 50]
        issues = timing_issues(report, [])
        self.assertEqual(len(issues), 6)
        self.assertTrue(all("overlapping closed opening" in issue for issue in issues))
