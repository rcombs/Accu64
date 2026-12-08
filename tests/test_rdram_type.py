import unittest

from tools.check_rdram_type import MANUFACTURER, TYPE, memory_map


def transcript(word=TYPE, manufacturer=MANUFACTURER, generation=1):
    value = f"{word:08x}"
    prefix = "ACCU64/1"
    rows = [
        f"{prefix} BEGIN {generation} 5",
        f"{prefix} 160 OBSERVED 00800000 00000000 00000000 boot.main.memsize",
        f"{prefix} 1244 OBSERVED 0000000a 00000000 00000000 map.rdram-registers.defined-read",
    ]
    registers = [word, 0, 0, 0, 0, 0, 0, 0, 0, manufacturer]
    for index, data in enumerate(registers):
        rows.append(f"{prefix} MEMMAP 1244 {0xa3f00000 + 4 * index:08x} 00000000 00000000 {data:08x}")
    rows.extend((
        f"{prefix} 1278 MATCH {value} {value} {value} map.rdram.broadcast-type-write",
        f"{prefix} MEMMAP 1278 a3f80000 {value} 13579be0 {value}",
        f"{prefix} 1279 OBSERVED {value} 00000000 00000000 map.rdram.broadcast-type-read",
        f"{prefix} MEMMAP 1279 a3f80000 {value} 00000000 {value}",
        f"{prefix} 1281 MATCH {value} {value} {value} map.rdram.cached-register-read",
        f"{prefix} MEMMAP 1281 83f00000 {value} 00000000 {value}",
        f"{prefix} END {generation}",
    ))
    return "\n".join(rows)


class RdramTypeTests(unittest.TestCase):
    def test_all_type_paths_without_refresh_row(self):
        result = memory_map(transcript(), 1)
        self.assertEqual(len(result["observations"]), 7)
        self.assertTrue(all(row["match"] for row in result["observations"]))

    def test_wrong_type_detected_even_when_result_rows_match(self):
        wrong = TYPE ^ (1 << 24)
        text = transcript(wrong, generation=1) + "\n" + transcript(generation=2)
        result = memory_map(text, 1)
        self.assertEqual({row["xor"] for row in result["observations"]}, {"01000000"})
        self.assertFalse(any(row["match"] for row in result["observations"]))
        self.assertTrue(all(row["match"] for row in memory_map(text, 2)["observations"]))

    def test_rejects_unqualified_manufacturer_and_missing_detail(self):
        with self.assertRaisesRegex(ValueError, "Unqualified"):
            memory_map(transcript(manufacturer=0x5000), 1)
        text = "\n".join(line for line in transcript().splitlines() if "MEMMAP 1279" not in line)
        with self.assertRaisesRegex(ValueError, "detail addresses"):
            memory_map(text, 1)


if __name__ == "__main__":
    unittest.main()
