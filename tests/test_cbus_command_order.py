"""Exercise the distinction between a tagged winner and initial-bit retention."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_cbus_command_order as cbo


class CommandOrderTests(unittest.TestCase):
    def read_initials(self, bits, outcomes):
        rows = [
            dict(shape=initial, phase=0, delay=82, clients=cbo.BOTH, tap="none", probe=cbo.NONE,
                 reply=[121, 126], offer_clocks=100, conflict=bits[initial], resolution=outcomes[initial])
            for initial in (0, 1)
        ]
        return cbo.compare(rows, 0x1b6408)["same_register"][0]["result"]

    def test_matched_initial_states_select_one_winner(self):
        self.assertEqual(self.read_initials([1, 1], ["rsp-last", "rsp-last"]), "rsp-last")

    def test_both_tags_alone_do_not_resolve_which_effect_won(self):
        self.assertEqual(self.read_initials([0, 1], ["cpu-last", "rsp-last"]), "initial-retained")
        self.assertEqual(self.read_initials([1, 0], ["rsp-last", "cpu-last"]), "initial-inverted")
        self.assertEqual(self.read_initials([0, 0], ["cpu-tag-only", "cpu-last"]), "incomplete-tags")
