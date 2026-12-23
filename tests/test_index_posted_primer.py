"""Check that IPR1 compares only the same phase and BANK aperture."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_index_posted_primer import contrasts


def visit(index, arm, lead=384, launch=(100, 120), bank=0x30000):
    return dict(index=index, arm=arm, flags=0, visit=0, phase=1, placement="same-bank",
                stores=4, gap=0, lead=lead, launch=launch, ri=(0x20000, bank),
                combined=263 if index == 0 else 364, witness_clocks=43 if index == 1 else 35)


class RowPrimerControls(unittest.TestCase):
    def test_matched_triplet_subtracts_the_register_control(self):
        rows = [visit(0, "register-control"), visit(1, "witness-A", launch=(105, 124)), visit(2, "witness-B")]
        [pair] = contrasts(rows)
        self.assertEqual(pair["launch"], (105, 120))
        self.assertEqual((pair["extra_a"], pair["extra_b"]), (101, 101))
        self.assertEqual((pair["witness_a"], pair["witness_b"]), (43, 35))

    def test_unmatched_lead_bank_or_aperture_cannot_supply_a_peer(self):
        rows = [visit(0, "register-control"), visit(1, "witness-A")]
        for peer in (visit(2, "witness-B", lead=2810), visit(2, "witness-B", bank=0x20000),
                     visit(2, "witness-B", launch=(121, 126))):
            with self.subTest(peer=peer):
                self.assertEqual(contrasts(rows + [peer]), [])
