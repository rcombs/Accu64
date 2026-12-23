"""Round-trip the packed optical wire format through the C renderer."""

import ctypes
import io
import os
from pathlib import Path
import random
import struct
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import decode
from test_report import summary_packet

try:
    from PIL import Image
except ImportError:
    Image = None


ROOT = Path(__file__).resolve().parents[1]
GRAPHICS_STUB = r'''
#include <assert.h>
#include <stdint.h>
typedef uint8_t surface_t;
static inline uint32_t graphics_make_color(unsigned r, unsigned g, unsigned b, unsigned a)
{
    (void)a;
    return (r & 248) << 16 | (g & 248) << 8 | (b & 248);
}
static inline void graphics_draw_box(surface_t *pixels, int x, int y, int w, int h, uint32_t color)
{
    assert(x >= 0 && y >= 0 && x + w <= 320 && y + h <= 240);
    for (int row = y; row < y + h; row++)
        for (int col = x; col < x + w; col++) {
            uint8_t *p = &pixels[(row * 320 + col) * 3];
            p[0] = color >> 16;
            p[1] = color >> 8;
            p[2] = color;
        }
}
'''


def packet(magic, count, page, total, body):
    data = decode.HEADER.pack(magic, 1, count, page, total, 7) + body
    return (data + struct.pack(">I", zlib.crc32(data))).ljust(200, b"\0")


@unittest.skipIf(Image is None, "Install Pillow for optical tests")
class PackedGridTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        work = TemporaryDirectory()
        cls.addClassCleanup(work.cleanup)
        directory = Path(work.name)
        (directory / "rdk.h").write_text(GRAPHICS_STUB)
        cls.libraries = []
        for purple in (0, 1):
            library = directory / f"grid-{purple}.so"
            mapping = [] if purple else ["-DACCU64_HUE_PURPLE=0"]
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-shared", "-fPIC", *mapping, "-I", directory,
                            ROOT / "src/optical_grid.c", "-o", library], check=True)
            lib = ctypes.CDLL(str(library))
            lib.accu_grid_fit.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_bool]
            lib.accu_grid_fit.restype = ctypes.c_uint
            lib.accu_draw_grid.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint, ctypes.c_bool]
            lib.accu_draw_grid.restype = None
            cls.libraries.append(lib)

    def draw(self, packets, hue, *, purple=True):
        data = b"".join(packets)
        lib = self.libraries[purple]
        count = lib.accu_grid_fit(data, len(packets), hue)
        frame = ctypes.create_string_buffer(bytes((9, 20, 32)) * (320 * 240))
        lib.accu_draw_grid(frame, data, count, hue)
        return count, Image.frombytes("RGB", (320, 240), frame.raw[:320 * 240 * 3])

    def decode(self, frame):
        planes = tuple(channel.tobytes() for channel in frame.convert("YCbCr").split())
        return decode.packed_optical_pages(planes, *frame.size)

    def test_purple_replacement_has_its_own_header_and_reuses_orange(self):
        data = packet(b"AC64", 1, 0, 1, decode.RECORD.pack(1, 4, 0x2222, 0, 0))
        _, original = self.draw([data], True, purple=False)
        _, swapped = self.draw([data], True)
        self.assertNotEqual(original.getpixel((31, 19)), swapped.getpixel((31, 19)))
        # The one-entry directory starts with nibbles 0, 0, 0, 2.
        self.assertEqual(swapped.getpixel((10, 24)), (0, 0, 0))
        self.assertEqual(swapped.getpixel((28, 24)), (136, 32, 8))
        self.assertEqual(self.decode(original), [decode.decode(data)])
        self.assertEqual(self.decode(swapped), [decode.decode(data)])
        scaled = swapped.resize((1280, 960), Image.Resampling.BICUBIC)
        planes = tuple(channel.tobytes() for channel in scaled.convert("YCbCr").split())
        offsets, payload = decode.optical_grid.unpack(planes, *scaled.size, wide=True, full=True)
        self.assertEqual(decode.packed_payload_pages(offsets, payload), [decode.decode(data)])
        recovered = decode.optical_grid.unpack(planes, *scaled.size, seed=payload)
        self.assertEqual(decode.packed_payload_pages(*recovered), [decode.decode(data)])

    def test_full_result_packets(self):
        rng = random.Random(64)
        packets = [packet(b"AC64", 10, page, 15, b"".join(
            decode.RECORD.pack(60000 + i, 4, rng.getrandbits(32), 0, 0)
            for i in range(page * 10, (page + 1) * 10))) for page in range(15)]
        for hue, expected in ((True, 14), (False, 7)):
            count, frame = self.draw(packets, hue)
            self.assertEqual(count, expected)
            pages = [decode.decode(p) for p in packets[:count]]
            self.assertEqual(self.decode(frame), pages)
            if hue:
                scaled = frame.resize((1280, 960), Image.Resampling.BICUBIC)
                planes = tuple(channel.tobytes() for channel in scaled.convert("YCbCr").split())
                parts = decode.optical_grid.unpack(planes, *scaled.size, wide=True)
                self.assertEqual(decode.packed_payload_pages(*parts), pages)
                photo = io.BytesIO()
                frame.resize((720, 480), Image.Resampling.BICUBIC).save(
                    photo, "JPEG", quality=75, subsampling=2)
                photo.seek(0)
                with Image.open(photo) as image:
                    self.assertEqual(self.decode(image), pages)

    def test_summary(self):
        data = summary_packet()
        header = data[:4] + b"\x02" + data[5:decode.SUMMARY_HEADER.size]
        payload = header + b"Git 1234567".ljust(decode.SUMMARY_BUILD_BYTES, b"\0")
        versioned = (payload + struct.pack(">I", zlib.crc32(payload))).ljust(decode.PAGE_BYTES, b"\0")
        packets = [data, versioned]
        for version in (7, 8):
            payload = bytearray(data[:decode.SUMMARY_HEADER.size])
            payload[4] = version
            payload.extend(b"Git 1234567".ljust(decode.SUMMARY_BUILD_BYTES, b"\0"))
            payload.extend(b"\0" * (decode.SUMMARY_SIZES[version] - 4 - len(payload)))
            payload += struct.pack(">I", zlib.crc32(payload))
            packets.append(payload.ljust(decode.PAGE_BYTES, b"\0"))
        for packet_data in packets:
            for hue in (True, False):
                _, frame = self.draw([packet_data], hue)
                self.assertEqual(self.decode(frame), [decode.decode(packet_data)])
                if hue:
                    # The packet directory starts with a zero high byte.
                    self.assertEqual(frame.crop((10, 24, 22, 26)).getcolors(), [(24, (0, 0, 0))])

    def test_cropped_binary_grid_with_white_payload_row(self):
        data = summary_packet()
        _, frame = self.draw([data], False)
        # A bright row in the unused data area mimics the first report page's
        # nearly white binary row in a native OBS capture.
        frame.paste((248, 248, 248), (10, 154, 310, 156))
        self.assertEqual(self.decode(frame.crop((0, 7, 320, 229))), [decode.decode(data)])
