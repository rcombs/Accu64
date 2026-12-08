"""Exercise the IPL3 pre-clear RDRAM packet reader."""

import struct
import unittest

from tools import check_boot_rdram as rdram


class BootProbeTests(unittest.TestCase):
    def test_distinct_expansion_windows_and_base_memory_absence(self):
        header = [rdram.MAGIC, 4, 1, 0x800000] + [0] * 15
        capture = rdram.HEADER.pack(*header)
        capture += b"".join(rdram.PAGE.pack(address, 1, 2, 0) + bytes(rdram.PAGE_BYTES)
                            for address in rdram.ADDRESSES)
        capture += rdram.DONORS.pack(*[0] * 8)
        capture += b"".join(rdram.SUMMARY.pack(address, 1, 2, 0, 0, 0)
                            for address in rdram.SUMMARY_ADDRESSES)
        first, second = rdram.EXPANSION_ADDRESSES
        upper = rdram.PAGE.pack(first, 0xfffffff0, 0x10, 0) + bytes(rdram.PAGE_BYTES)
        upper += rdram.PAGE.pack(second, 17, 23, 0) + bytes([0xff]) * rdram.PAGE_BYTES
        decoded = rdram.decode(capture + upper)["expansion"]
        self.assertEqual(decoded["rows"]["5345a0"]["count_span"], 32)
        self.assertEqual(decoded["rows"]["5355a0"]["nonzero_bytes"], 4096)
        self.assertEqual(decoded["adjacent_differing_bits"], 32768)

        base = rdram.HEADER.pack(*[rdram.MAGIC, 4, 1, 0x400000, *header[4:]]) + capture[rdram.HEADER.size:]
        self.assertEqual(rdram.decode(base + bytes(len(upper)))["expansion"],
                         {"sampled": False, "rows": {}})
        with self.assertRaisesRegex(ValueError, "base-memory boot"):
            rdram.decode(base + upper)
        legacy = struct.pack(">II", rdram.MAGIC, 3) + capture[8:]
        self.assertNotIn("expansion", rdram.decode(legacy))


if __name__ == "__main__":
    unittest.main()
