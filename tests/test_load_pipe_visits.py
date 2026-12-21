"""Keep each LoadBlock visit and its pre-START refresh witness binding."""

import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import check_rdp_load_pipe as pipe


class LoadPipeVisits(unittest.TestCase):
    def setUp(self):
        self.reference = json.loads((ROOT / "tests/rdp_load_pipe/timing-reference-v4.json").read_text())
        self.data = dict(version=6, passes=[])
        for age in pipe.STREAM_REFRESH_AGES[self.data["version"]]:
            visit = {}
            for name, bounds in self.reference.items():
                rows = {arm: dict(refresh_value=0x20000, refresh_edge=0xffffff00,
                                  refresh_open=age - 256, offers=[dict(before=dict(unread=0))])
                        for arm in pipe.ARMS}
                rows["contrasts"] = {
                    kind: dict(data_end_to_current=b["data_end_to_current"], pre_offer_unread=[1528],
                               post_final_unread=[x[0] for x in b["post_final_unread"]])
                    for kind, b in bounds["contrasts"].items() if kind in pipe.GATES
                }
                visit[name] = rows
            self.data["passes"].append(visit)
        self.assertEqual(pipe.timing_issues(self.data, self.reference), [])

    def test_wrong_bank_in_one_arm(self):
        self.data["passes"][1]["2048_dxt256"]["single"]["refresh_value"] |= 0x10000
        issues = pipe.timing_issues(self.data, self.reference)
        self.assertEqual(issues, ["pass 2 2048_dxt256 single: invalid pre-START RI phase"])

    def test_third_cut_in_last_reverse_pass(self):
        contrasts = self.data["passes"][3]["3200_dxt103"]["contrasts"]
        contrasts["repeated_minus_single_with_pipe"]["post_final_unread"][2] = 2520
        issues = pipe.timing_issues(self.data, self.reference)
        self.assertEqual(len(issues), 1)
        self.assertIn("pass 4", issues[0])
        self.assertIn("unread at +768", issues[0])
