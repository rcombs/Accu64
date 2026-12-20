"""AFP1 length anchors and legacy captures."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_ai_fifo_phase as fifo


def packet(version):
    header = [0] * 43
    header[:3] = 0x41465031, version, 1
    header[7:11] = 1520, 22, fifo.PHASE_GAP, fifo.REPLENISH_DELAY
    row = [0] * 199
    row[2] = 2
    row[101:103] = 800000, 800030
    trial = fifo.TRIAL.pack(*row) if version == 1 else fifo.ANCHORED.pack(*row, 40000, 40032, 2080, 2072)
    return fifo.HEADER.pack(*header) + trial * fifo.TRIALS


class FifoPackets(unittest.TestCase):
    def test_length_anchor(self):
        for version in (1, 2):
            trial = fifo.decode(packet(version))["visits"][-1]["reverse"]["late"]
            self.assertEqual(len(trial["retraces"]), 5)
            if version == 1:
                self.assertIsNone(trial["refill"])
            else:
                self.assertEqual(trial["refill"], dict(edge=[40000, 40032], prior=2080, next=2072,
                                                       to_promotion=[759968, 760030]))

    def test_wrong_layout(self):
        with self.assertRaises(ValueError):
            fifo.decode(packet(1)[:fifo.HEADER.size] + packet(2)[fifo.HEADER.size:])
