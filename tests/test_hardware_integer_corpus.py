import json
import struct
import unittest

from tools.import_hardware_integer_corpus import (
    ALU, MD, FIXED, MERGE_W, FAMILIES, PROVENANCE, SOURCES, indices, record, states,
)


class HardwareIntegerData(unittest.TestCase):
    def test_documented_memory_sections_and_bounds(self):
        initial, final = struct.pack(">3Q", 1, 2, 0), struct.pack(">3Q", 1, 2, 3)
        header = struct.pack(">8I", 32, 0, 32, 56, 24, 0, 0, 0)
        self.assertEqual(states(header + initial + final), (initial, final))
        for data in (header[:20], header + initial, header + initial + final[:20]):
            with self.assertRaises(ValueError):
                states(data)
        self.assertEqual(record(initial, final, ALU, 0), (1, 2, [(0, 3, 0)]))

    def test_hardware_muldiv_output_order(self):
        # Thar0 fca9f406 mult_data.bin's first numeric record stores LO, HI.
        a, b = 0x4f765dcdc4665527, 0xdaeec82f72a7945a
        initial = struct.pack(">4Q", a, b, 0, 0)
        final = struct.pack(">4Q", a, b, 0x1fa57bb6, 0x6c224b68)
        self.assertEqual(record(initial, final, MD, 0),
                         (a, b, [(0, 0x6c224b68, 0x1fa57bb6)]))

    def test_fixed_fields_and_full_width_merge_results(self):
        initial = struct.pack(">33Q", 0x1234567889abcdef, *([0] * 32))
        final = struct.pack(">33Q", 0x1234567889abcdef, *range(0x100000000, 0x100000020))
        result = record(initial, final, FIXED, 0)[2]
        self.assertEqual(result[0], (0, 0x100000000, 0))
        self.assertEqual(result[-1], (31, 0x10000001f, 0))
        # Published LWR memory data deliberately preserves noncanonical upper
        # source bits on partial merges. The importer must not truncate them.
        a, b = 0xa5a5a5a5daeec82f, 0x4f765dcd
        values = [0xa5a5a5a5daeec84f, 0xa5a5a5a5daee4f76, 0xa5a5a5a5da4f765d, b]
        initial = struct.pack(">14Q", a, b, *([0] * 12))
        final = struct.pack(">14Q", a, b, *values, *([0] * 8))
        self.assertEqual(record(initial, final, MERGE_W, 0)[2],
                         [(i, value, 0) for i, value in enumerate(values)])
        final = struct.pack(">14Q", a, b, *values, 1, *([0] * 7))
        with self.assertRaises(ValueError):
            record(initial, final, MERGE_W, 0)

    def test_sampling_and_pinned_provenance(self):
        for count in (16, 32, 64):
            chosen = indices(16384, count)
            self.assertEqual(len(chosen), count)
            self.assertEqual(len(set(chosen)), count)
            self.assertEqual(chosen[:4], list(range(4)))
            self.assertEqual(chosen[-4:], list(range(16380, 16384)))
        source, provenance = json.loads(SOURCES.read_text()), json.loads(PROVENANCE.read_text())
        self.assertEqual(provenance["commit"], "fca9f40600f3bad680235b55d5a6ada486094418")
        self.assertEqual(provenance["license"], "CC-BY-SA-4.0")
        self.assertEqual(provenance["vectors_per_group"], [256,512,384,384,384,384])
        by_name = {item["name"]: item for item in source["files"]}
        for family in provenance["families"]:
            self.assertEqual(family["sha256"], by_name[family["file"]]["sha256"])
        self.assertEqual(len(FAMILIES), 29)
