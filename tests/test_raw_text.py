"""The firmware's text transport must round-trip through a plain terminal log."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import raw_text

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "text_export.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
static void line(struct text_chunk *c, const char *format, ...)
{
    (void)c;
    char text[ACCU_TEXT_LINE_BYTES];
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    assert(n > 0 && (size_t)n < sizeof text);
    fputs(text, stdout);
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    size_t size = strtoul(argv[1], NULL, 10);
    unsigned char *data = malloc(size + 1);
    assert(data);
    for (size_t i = 0; i < size; ++i) data[i] = i;
    accu_raw_text(1809, data, size, NULL, line);
    free(data);
}
'''


def frame(data=b"abc", test_id=1809):
    crc = zlib.crc32(data)
    header = f"{test_id} {len(data)} {crc:08x}\n".encode()
    chunks = b"".join(f"ACCU64/1 RAW_DATA {i} {data[i:i+96].hex()}\n".encode()
                      for i in range(0, len(data), 96))
    return b"ACCU64/1 RAW_BEGIN " + header + chunks + b"ACCU64/1 RAW_END " + header


class RawText(unittest.TestCase):
    def test_firmware_encoder_round_trip_and_line_bounds(self):
        with TemporaryDirectory() as work:
            path = Path(work)
            (path / "main.c").write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), str(ROOT / "src/text_export.c"),
                            str(ROOT / "src/report.c"), str(path / "main.c"),
                            "-o", str(path / "test")], check=True)
            for size in (0, 1, 95, 96, 97, 256, 25728, 70001):
                with self.subTest(size=size):
                    text = subprocess.check_output([path / "test", str(size)])
                    data = bytes(i % 256 for i in range(size))
                    self.assertEqual(text, frame(data))
                    self.assertEqual(raw_text.extract(text), data)
                    self.assertTrue(all(len(line) < 512 for line in text.splitlines()))
                    self.assertTrue(all(b == 10 or 32 <= b < 127 for b in text))

    def test_terminal_noise_crlf_multiple_ids_and_repeated_exports(self):
        text = (b"screen log\r\nACCU64/1 IDENT ...\r\n" + frame(b"first") + frame(b"other", 1800) +
                frame(b"last") + b"ACCU64/1 END 2\n").replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        self.assertEqual(raw_text.extract(text), b"last")
        self.assertEqual(raw_text.extract(text, 1800), b"other")
        self.assertEqual(len(raw_text.captures(text)), 3)
        with self.assertRaisesRegex(ValueError, "ID 42"):
            raw_text.extract(text, 42)

    def test_rejects_lost_corrupt_duplicate_and_unframed_records(self):
        good = frame(bytes(range(200)))
        lines = good.splitlines(keepends=True)
        broken = [b"".join(lines[:-1]), b"".join(lines[1:]), b"".join(lines[:2] + lines[3:]),
                  good.replace(b"RAW_DATA 96", b"RAW_DATA 97"),
                  good.replace(b"00010203", b"00010204"),
                  good.replace(b"RAW_END 1809", b"RAW_END 1808"),
                  b"".join(lines[:2] + lines[1:]), lines[0] + good,
                  good.replace(b"00010203", b"xxx10203"),
                  good.replace(b"00010203", b"0010203"),
                  good.replace(b"RAW_BEGIN 1809", b"RAW_BEGIN 65536")]
        for text in broken:
            with self.subTest(text=text[:80]), self.assertRaises(ValueError):
                raw_text.extract(text + frame(b"later passing capture"))

    def test_legacy_packets_remain_opaque(self):
        for data in (b"MUL1\0\0\0\3", bytes(range(256))):
            self.assertEqual(raw_text.unwrap(data, 1809), data)


if __name__ == "__main__":
    unittest.main()
