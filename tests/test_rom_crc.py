"""Legacy ROM checksum compatibility and header-only writes."""

from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

from tools import rom_crc


ROOT = Path(__file__).resolve().parents[1]


class RomCrcTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        image = bytearray(rom_crc.CHECKSUM_END + 32)
        image[:4] = bytes.fromhex("80371240")
        image[0x3C:0x40] = b"ED\x00\x02"
        state = 0x12345678
        for offset in range(rom_crc.CHECKSUM_START, rom_crc.CHECKSUM_END, 4):
            state = (1664525 * state + 1013904223) & 0xFFFFFFFF
            struct.pack_into(">I", image, offset, state)
        cls.image = bytes(image)
        # Independently calculated by rasky/chksum64 (the former SDK tool).
        cls.expected = (0x743E4E69, 0x22D6296B)

    def test_reference_vector(self):
        self.assertEqual(rom_crc.calculate(self.image), self.expected)

    def test_rejects_truncated_or_swapped_input(self):
        with self.assertRaisesRegex(ValueError, "complete 1 MiB"):
            rom_crc.calculate(self.image[:rom_crc.CHECKSUM_END - 1])
        swapped = bytearray(self.image)
        swapped[::2], swapped[1::2] = swapped[1::2], swapped[::2]
        with self.assertRaisesRegex(ValueError, "big-endian"):
            rom_crc.calculate(swapped)

    def test_cli_preserves_rom_and_checks_without_writing(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "test.z64"
            path.write_bytes(self.image)
            command = [sys.executable, str(ROOT / "tools/rom_crc.py"), str(path)]
            result = subprocess.run(command + ["--check"], capture_output=True)
            self.assertEqual(result.returncode, 1)
            self.assertEqual(path.read_bytes(), self.image)
            subprocess.run(command, check=True, capture_output=True)
            expected = bytearray(self.image)
            struct.pack_into(">II", expected, 0x10, *self.expected)
            self.assertEqual(path.read_bytes(), expected)
            subprocess.run(command + ["--check"], check=True, capture_output=True)
            subprocess.run(command, check=True, capture_output=True)
            self.assertEqual(path.read_bytes(), expected)


if __name__ == "__main__":
    unittest.main()
