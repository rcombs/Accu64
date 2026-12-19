from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from replay_order import legacy_order, replay_commands, replay_observation, saved_order


REPORT = """ACCU64/1 BEGIN 3 4
ACCU64/1 1 EXPECTED 24 0 0 BREAK
ACCU64/1 24 MATCH 1 1 0 Control
ACCU64/1 160 PENDING 0 0 0 Omitted
ACCU64/1 417 SKIPPED 100000 0 0 Targeted
ACCU64/1 END 3
"""
ORDER = """ACCU64/1 ORDER BEGIN 3 3
ACCU64/1 ORDER ID 24
ACCU64/1 ORDER ID 417
ACCU64/1 ORDER ID 1
ACCU64/1 ORDER END 3
"""


class ReplayOrderTests(unittest.TestCase):
    def test_observation_uses_order_and_reports_skips(self):
        self.assertEqual(replay_observation(REPORT + ORDER, None),
                         ([24, 417, 1], {417: (0x100000, 0, 0)}))
        with self.assertRaisesRegex(ValueError, "Missing replay results"):
            replay_observation(REPORT + ORDER.replace("ID 417", "ID 160"), None)

    def test_invalid_frame(self):
        with self.assertRaisesRegex(ValueError, "mismatched"):
            saved_order(ORDER.replace("END 3", "END 4"))
        with self.assertRaisesRegex(ValueError, "duplicate"):
            saved_order(ORDER.replace("ID 417", "ID 24"))

    def test_legacy_plain_shuffle(self):
        self.assertEqual(legacy_order(REPORT, 3, 1), [160, 417, 1, 24])

    def test_full_order_is_chunked_under_usb_limit(self):
        ids = list(range(1000, 2500))
        begin, *chunks, run = replay_commands(ids)
        self.assertEqual(begin, "REPLAY BEGIN")
        self.assertEqual(run, "REPLAY RUN 1500")
        self.assertTrue(all(len(line) + 1 < 256 for line in chunks))
        self.assertEqual([int(word) for line in chunks for word in line.split()[1:]], ids)
