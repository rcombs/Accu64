"""Check old and new #2433 packets, including truncated schedules on failure."""

from itertools import product
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_mmio_bus as bus
import check_mmio_sp_train as train


class TimingPackets(unittest.TestCase):
    def test_refresh_bracket_only_on_anchored_probe(self):
        for version, mode, expected in ((3, 1, None), (4, 1, [165, 202]), (4, 3, None)):
            header = bus.HEADER.pack(b"MBC1", version, mode, 1, bus.ROW.size, *([0] * 9))
            row = [0] * 28
            row[1:3] = [1, 2]
            row[14] = 32
            row[-1] = 165 << 16 | 202
            result = bus.decode(header + bus.ROW.pack(*row))["rows"][0]
            self.assertEqual(result["refresh_age"], expected)
            self.assertEqual(result["second_terminal"], None if expected else row[-1])

    def test_single_load_schedule(self):
        for compact in (False, True):
            ages = (42, 56) if compact else train.SINGLE_AGES
            targets = (0, 4) if compact else range(5)
            for extended in (False, True):
                plan = list(product(ages + ((67, 69) if extended else ()), range(3), targets))
                rows = []
                for visit in range(1 if compact else 2):
                    for age, direction, target in reversed(plan) if visit else plan:
                        row = [0] * 40
                        row[1] = 160
                        row[24:28] = visit, direction, target, 1
                        row[35] = age
                        rows.append(train.PAGE_ROW.pack(*row))
                for count in (len(rows), len(ages) * 3 * len(targets) + 1):
                    if count > len(rows):
                        continue
                    tag = b"MST5" if compact else b"MST3"
                    header = train.HEADER.pack(int.from_bytes(tag, "big"), count, 160, 1,
                                               0, 0, 0, 0, 2048, 1, 0, 0, 0)
                    report = train.decode(header + bytes(16) + b"".join(rows[:count]))
                    self.assertEqual(report["expected"], len(rows))
