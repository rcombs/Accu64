"""Keep BANK sweep contrasts local to the observed demand opening."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_ri_collision_demand import contrasts


def sample(index, kind, offset, opening, clocks, confirmations=(True, True)):
    return dict(index=index, kind=kind, offset=offset, phase=0, bank=0,
                errors=0, stage=1, opening=opening, clocks=clocks,
                nominal_issue=2 * offset, bank_changed=list(confirmations))


class BankAdmissionContrasts(unittest.TestCase):
    def test_overlapping_edge_retains_both_quiet_latencies(self):
        word = sample(0, "uncached-word", 0, [-4, 6], 92)
        refill = sample(1, "clean-refill", 0, [-3, 7], 94)
        rows = [word, refill,
                sample(2, "uncached-word", -144, [-300, -260], 37),
                sample(3, "uncached-word", 144, [260, 300], 40),
                sample(4, "clean-refill", -144, [-300, -260], 39),
                sample(5, "clean-refill", 144, [260, 300], 39)]
        near = next(pair for pair in contrasts(rows) if pair["word"] == 0)
        self.assertEqual(word["baseline"], [2, 3])
        self.assertEqual(near["opening"], [-3, 6])
        self.assertEqual(near["refill_minus_word"], [0, 3])

    def test_broad_brackets_do_not_match_different_cuts_or_bank_outcomes(self):
        rows = [sample(0, "uncached-word", 4, [2, 50], 80),
                sample(1, "clean-refill", 8, [10, 60], 74),
                sample(2, "clean-refill", 4, [3, 48], 80, (False, True)),
                sample(3, "uncached-word", 144, [260, 300], 37),
                sample(4, "clean-refill", 144, [260, 300], 39)]
        self.assertEqual([(p["word"], p["refill"]) for p in contrasts(rows)], [(3, 4)])
