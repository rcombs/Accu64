"""Exercise the actual C encoder with the independent ZXing-C++ reader."""

import ctypes
import os
from pathlib import Path
import random
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

from tools import decode
import test_report

try:
    from PIL import Image, ImageFilter
    import zxingcpp
except ImportError:
    Image = None

ROOT = Path(__file__).resolve().parents[1]


class EncoderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = TemporaryDirectory()
        cls.addClassCleanup(cls.work.cleanup)
        library = Path(cls.work.name) / "datamatrix.so"
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-shared", "-fPIC", ROOT / "src/datamatrix.c", "-o", library], check=True)
        cls.library = ctypes.CDLL(str(library))
        cls.encode = cls.library.accu_datamatrix
        cls.encode.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t]
        cls.encode.restype = ctypes.c_bool

    def modules(self, packet):
        out = (ctypes.c_ubyte * (48 * 48))()
        self.assertTrue(self.encode(out, packet, len(packet)))
        return bytes(out)

    def frame(self, packet):
        modules = self.modules(packet)
        symbol = Image.frombytes("L", (48, 48), bytes(0 if v else 255 for v in modules))
        frame = Image.new("L", (320, 240), 20)
        frame.paste(255, (56, 24, 264, 232))
        frame.paste(symbol.resize((192, 192), Image.Resampling.NEAREST), (64, 32))
        return frame

    def test_bounds(self):
        out = (ctypes.c_ubyte * (48 * 48))()
        self.assertFalse(self.encode(out, b"", 0))
        self.assertFalse(self.encode(out, bytes(173), 173))
        self.assertEqual(set(self.modules(bytes(172))), {0, 1})

    @unittest.skipIf(Image is None, "Install Pillow and zxing-cpp for optical tests")
    def test_binary_round_trip(self):
        rng = random.Random(64)
        for length in (1, 33, 48, 168, 171, 172):
            for packet in (bytes(length), bytes([255]) * length, rng.randbytes(length)):
                with self.subTest(length=length, prefix=packet[:4]):
                    result = zxingcpp.read_barcode(self.frame(packet))
                    self.assertIsNotNone(result)
                    self.assertEqual(result.bytes, packet)

    @unittest.skipIf(Image is None, "Install Pillow and zxing-cpp for optical tests")
    def test_packets_and_photo_distortions(self):
        # Use the C report encoder fixture, with real CRCs and embedded NULs.
        test_report.ReportTest.setUpClass()
        packets = [
            test_report.summary_packet()[:33],
            test_report.ReportTest.encoded_summary[:decode.SUMMARY_SIZES[2]],
            test_report.ReportTest.data[:48],
            test_report.ReportTest.cartridge_pages[200:282],
            test_report.ReportTest.unknown_pages[200:218],
        ]
        for packet in packets:
            expected = decode.decode(packet.ljust(200, b"\0"))
            frame = self.frame(packet)
            canvas = Image.new("L", (480, 400), 20)
            canvas.paste(frame, (80, 80))
            perspective = canvas.transform((480, 400), Image.Transform.PERSPECTIVE,
                                          (1, .12, -10, .04, 1, -7, .0003, .0002),
                                          Image.Resampling.BICUBIC)
            variants = [frame, frame.rotate(12, resample=Image.Resampling.BICUBIC, expand=True),
                        frame.transpose(Image.Transpose.ROTATE_90), perspective,
                        frame.filter(ImageFilter.GaussianBlur(.65))]
            for index, photo in enumerate(variants):
                with self.subTest(magic=packet[:4], variant=index):
                    self.assertEqual(decode.photograph(photo), expected)
            path = Path(self.work.name) / "photo.png"
            frame.save(path)
            result = subprocess.run([sys.executable, ROOT / "tools/decode.py", path,
                                     "--datamatrix"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)

    @unittest.skipIf(Image is None, "Install Pillow and zxing-cpp for optical tests")
    def test_damage_and_invalid_payload(self):
        packet = test_report.summary_packet()[:33]
        damaged = self.frame(packet)
        damaged.paste(255, (100, 80, 112, 92))
        self.assertEqual(decode.photograph(damaged), decode.decode(test_report.summary_packet()))
        corrupt = bytearray(packet)
        corrupt[12] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode.photograph(self.frame(bytes(corrupt)))
        with self.assertRaisesRegex(ValueError, "No Accu64"):
            decode.photograph(Image.new("L", (320, 240), 255))


if __name__ == "__main__":
    unittest.main()
