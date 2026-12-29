"""Check bounded RIT1 Count ordering and ambiguous resets from raw packets."""

import unittest

from tools import check_reset_timing as rit


NONCE = 0x11223345
BUDGET = 843_750_000


def packet(positive, first, checkpoints, *, version=1, profile=1, count_flags=0,
           ipl3_magic=rit.IPL3_COUNT_MAGIC):
    sdk = profile == 2
    seen = 0x801A007C if sdk else (positive - 8) & rit.MASK
    fields = [
        version, profile, 1, 2, 0, count_flags,  # Header and warm verdict
        1, 0, 0, 0x7E3634, 0, 0x801A007C, 0, 0,  # Devices and CPU
        0x801A0000, 0x801A00CC, 128, BUDGET,
        ipl3_magic, first, (first + 55_000) & rit.MASK, 0, 123,  # IPL3 and ELF
        *([0] * 10),  # Application Watch and exception witnesses
        0x524954A5, NONCE, NONCE ^ rit.MASK, 1, profile,
        (positive - 500) & rit.MASK, seen, positive, 0x1000,
    ]
    for count in checkpoints:
        fields.extend((0, 0) if count is None else (count, count ^ rit.MASK))
    fields.extend((3 if sdk else 2, 0xA52D78A5 ^ NONCE, 0))
    return rit.decode(rit.PACKET.pack(b"RIT1", *fields))


class ResetCountContinuityTests(unittest.TestCase):
    def test_rollover_between_checkpoint_and_first_ipl3_stamp(self):
        result = packet(0xFFFFFE00, 0x100, (0xFFFFFF00, 0xFFFFFFF0),
                        version=2, count_flags=16)
        rit.check(result, NONCE)
        self.assertEqual(result["retained"]["latest_checkpoint"], 0xFFFFFFF0)
        self.assertEqual(result["ipl3"]["from_latest_checkpoint"], 272)
        self.assertEqual(result["ipl3"]["count_continuity"], "indeterminate-zero-alias")

    def test_latest_checkpoint_can_follow_rollover(self):
        result = packet(0xFFFFFF00, 0x100, (0x40, 0xFFFFFFC0))
        rit.check(result, NONCE)
        self.assertEqual(result["retained"]["latest_checkpoint"], 0x40)
        self.assertEqual(result["ipl3"]["from_latest_checkpoint"], 192)

    def test_legacy_guest_success_with_a_backwards_jump_is_rejected(self):
        result = packet(900_000_000, 7_759_549, (900_000_128, 900_000_256))
        self.assertEqual(result["failed"], 0)
        self.assertEqual(result["ipl3"]["count_continuity"], "invalid")
        with self.assertRaisesRegex(ValueError, "outside the forward checkpoint window"):
            rit.check(result, NONCE)

    def test_sdk_uses_available_checkpoint_and_separates_later_count_zero(self):
        result = packet(900_000_000, 907_771_507, (None, 900_000_128),
                        version=2, profile=2, count_flags=8)
        rit.check(result, NONCE)
        self.assertEqual(result["ipl3"]["count_continuity"], "forward")
        self.assertEqual(result["ipl3"]["after_count_reset"], 0)

    def test_sdk_without_a_valid_checkpoint_preserves_its_reset_verdict(self):
        result = packet(900_000_000, 1, (None, None), version=2, profile=2)
        rit.check(result, NONCE)
        self.assertEqual(result["ipl3"]["count_continuity"], "no-checkpoint")
        self.assertIsNone(result["ipl3"]["from_latest_checkpoint"])

    def test_equal_count_or_full_budget_does_not_advance_within_window(self):
        for first in (900_000_128, 900_000_128 + BUDGET):
            with self.subTest(first=first):
                result = packet(900_000_000, first, (None, 900_000_128))
                with self.assertRaisesRegex(ValueError, "outside the forward checkpoint window"):
                    rit.check(result, NONCE)

    def test_missing_ipl3_magic_and_inconsistent_guest_flags_fail(self):
        for result, error in (
            (packet(900_000_000, 907_771_507, (900_000_128, None), ipl3_magic=0),
             "outside the forward checkpoint window"),
            (packet(900_000_000, 907_771_507, (900_000_128, None), version=2, count_flags=16),
             "guest and packet checker disagree"),
        ):
            with self.subTest(error=error), self.assertRaisesRegex(ValueError, error):
                rit.check(result, NONCE)


class ResetBankOrdinalTests(unittest.TestCase):
    def test_full_train_uses_closed_brackets_and_projects_the_phase(self):
        readings = [(-1, -15, -10), (0, -5, 5), (1, 10, 15)]
        fit = rit.fit_bank_brackets(readings)
        self.assertEqual(fit["period_constraints_count"], ["10", "15"])
        self.assertEqual(fit["launch_age_count"], ["-5/2", "5/2"])
        self.assertEqual(fit["min_symmetric_expansion_count"], "0")

    def test_inconsistent_train_reports_the_exact_expansion(self):
        fit = rit.fit_bank_brackets([(0, 0, 0), (1, 10, 10), (2, 24, 24)])
        self.assertEqual(fit["period_constraints_count"], ["14", "10"])
        self.assertEqual(fit["limiting_rank_pairs"], [[1, 2], [0, 1]])
        self.assertNotIn("launch_age_count", fit)
        self.assertEqual(fit["min_symmetric_expansion_count"], "1")
        self.assertEqual(fit["period_at_min_expansion_count"], "12")

    def test_full_train_keeps_a_skipped_line_across_count_wrap(self):
        rows = [
            dict(lines=0, old_open=0xffffffe0, new_close=0xfffffff0),
            dict(lines=2, old_open=0x12, new_close=0x21),
        ]
        self.assertEqual(rit.bank_ranked_brackets(rows, -2, 5),
                         [(-2, -37, -21), (0, 13, 28)])

    def test_count_wrap_and_missed_bank_toggles_preserve_the_line_index(self):
        period = 2979
        first = 0xFFF00000
        launch_last = first + 170 * period
        terminal_first = launch_last + 2379 * period
        terminal_last = terminal_first + 174 * period
        config = (0, 3093, 0x0c150c15, 525)
        ri = 0x7e3634

        def mark(count):
            return (count & rit.MASK, (count + 30) & rit.MASK, ri | 0x10000)

        raw = (bytes(rit.PACKET.size + rit.PHASE.size + rit.SPLIT_OBSERVATION.size)
               + rit.BANK_OBSERVATION.pack(*config, *mark(first), *mark(launch_last),
                                           *config, *mark(terminal_first), *mark(terminal_last),
                                           ri, (5958 << 16) | 1, ri, (5958 << 16) | 1))
        split = {"stages": [{"leave": (launch_last + 820) & rit.MASK},
                            {"entry": (terminal_first - 1400) & rit.MASK}]}
        result = rit.decode_bank(raw + rit.BANK_ORDINALS.pack(170, 174), split, 768, True, False)
        self.assertEqual(result["launch_age_count"], [790, 820])
        self.assertEqual(result["vector_to_terminal_edge_count"], [1400, 1430])
        self.assertEqual([p["edges"] for p in result["edge_index_candidates"]], [2379])

        unlabeled = rit.decode_bank(raw + rit.BANK_ORDINALS.pack(0, 174), split, 768, True, False)
        self.assertNotIn("edge_index_candidates", unlabeled)
        self.assertEqual(unlabeled["cuts"][0]["last"]["lo"], launch_last & rit.MASK)
