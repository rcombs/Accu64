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

    def test_cart_swap_packets_fill_one_hue_screen(self):
        row = decode.RECORD.pack(588, 4, 64, 0, 0)
        words = [0, 585, 64, 0, 0, 10, 1, 0, 0, 200] + [0] * 12
        packets = [packet(b"AC64", 1, 0, 21, row), packet(b"CH64", 0, 1, 21, b"")]
        packets.extend(packet(b"EE64", len(words), i, 21, struct.pack(">22I", *words))
                       for i in range(2, 21))
        # A damaged packet must leave the preceding and following packets readable.
        bad = bytearray(packets[4])
        bad[50] ^= 1
        count, frame = self.draw(packets[:4] + [bytes(bad)] + packets[5:], True)
        self.assertEqual(count, len(packets))
        frame = frame.resize((720, 480), Image.Resampling.BICUBIC)
        self.assertEqual(self.decode(frame), [decode.decode(p) for i, p in enumerate(packets) if i != 4])

    def test_full_paced_and_busy_trace_sizes_fit_two_hue_screens(self):
        words = [0, 585, 256, 0, 0, 14, 3, 2, 0, 200] + [0] * 12
        traces = [words[:3] + [i] + words[4:] +
                  ([0x12f + 2 * i] + [0] * 15 if i < 5 else []) for i in range(12)]
        for test_id, opcode in ((596, 4), (597, 5)):
            traces.extend([[0, test_id] + words[2:], [1, test_id, 256, opcode] + [0] * 31,
                           [2, test_id, 256, 0x30, 0x31] + [0] * 18])
        rows = [decode.RECORD.pack(i, 4, 64, 0, 0) for i in range(585, 596)]
        packets = [packet(b"AC64", 10, 0, 21, b"".join(rows[:10])),
                   packet(b"AC64", 1, 1, 21, rows[10]),
                   packet(b"CH64", 64, 2, 21, b"\x80" + bytes(63))]
        packets.extend(packet(b"EE64", len(trace), i, 21, struct.pack(f">{len(trace)}I", *trace))
                       for i, trace in enumerate(traces, start=3))
        count, first = self.draw(packets, True)
        remaining, second = self.draw(packets[count:], True)
        self.assertEqual(count + remaining, len(packets))
        self.assertEqual(self.decode(first) + self.decode(second), [decode.decode(p) for p in packets])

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
