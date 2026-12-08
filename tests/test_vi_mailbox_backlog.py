import unittest

from tools.check_vi_mailbox_backlog import timing


def observation(acceptance):
    return {
        "events": {"release": [20, 21], "resume": [40, 41], "post": [128, 130],
                   "take": [132, 134], "first_take": [135, 137]},
        "fields": [{}, {"post": [73, 75]}],
        "states": {"receive": {"tick": [65, 67]}, "terminal": {"tick": [109, 112], "current": 256},
                   "pre_dp": {"tick": [114, 117], "current": 256}},
        "irq": {"yield": {"raw": [29, 33]}, "final_sp": {"raw": [86, 90]},
                "dp": {"raw": [110, 119], "ack": [121, 123]}},
        "offers": [{"issue": [79, 83], "acceptance": acceptance}],
        "last_nonterminal": [101, 102],
    }


class GraphicsAcceptanceTimingTests(unittest.TestCase):
    def test_receive_can_start_before_acceptance(self):
        spans = timing(observation([79, 87]))
        self.assertEqual(spans["issue_to_acceptance"], [-4, 8])
        self.assertEqual(spans["final_sp_minus_acceptance"], [-1, 11])
        self.assertEqual(spans["acceptance_to_receive_entry"], [-22, -12])
        self.assertEqual(spans["acceptance_to_terminal"], [14, 33])
        self.assertEqual(spans["acceptance_to_raw_dp"], [23, 40])
        self.assertEqual(spans["acceptance_to_dp_ack"], [34, 44])
        self.assertEqual(spans["acceptance_to_graphics_post"], [41, 51])
        self.assertEqual(spans["acceptance_to_receive_return"], [45, 55])
        self.assertEqual(spans["raw_dp_to_post"], [9, 20])

    def test_missing_acceptance_only_removes_its_intervals(self):
        spans = timing(observation([79, 0]))
        self.assertIsNone(spans["acceptance_to_raw_dp"])
        self.assertIsNone(spans["acceptance_to_receive_entry"])
        self.assertEqual(spans["terminal_to_dp"], [-2, 18])
        self.assertEqual(spans["raw_dp_to_post"], [9, 20])
