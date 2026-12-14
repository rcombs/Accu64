"""Replay diagnostic streams without losing bytes at optical window boundaries."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "text_export.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void emit(void *context, struct text_chunk *chunk, accu_text_line line)
{
    unsigned count = *(unsigned *)context;
    for (unsigned i = 0; i < count; ++i)
        line(chunk, "ACCU64/1 SAMPLE %u %08x %s\n", i, i * 42, i % 2 ? "longer" : "x");
}

int main(void)
{
    unsigned count = 5000;
    uint32_t crc;
    size_t bytes = accu_text_export(emit, &count, 0, NULL, 0, &crc);
    unsigned char *full = malloc(bytes), slice[690];
    assert(full);
    assert(accu_text_export(emit, &count, 0, full, bytes, NULL) == bytes);
    const size_t offsets[] = {0, 1, 29, 170, 172, 65534, 65535, 65536, bytes - 1, bytes, bytes + 1};
    for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
        memset(slice, 0x5a, sizeof slice);
        assert(accu_text_export(emit, &count, offsets[i], slice + 1, sizeof slice - 2, NULL) == bytes);
        size_t length = offsets[i] < bytes ? bytes - offsets[i] : 0;
        if (length > sizeof slice - 2)
            length = sizeof slice - 2;
        if (length)
            assert(!memcmp(slice + 1, full + offsets[i], length));
        for (size_t tail = length + 1; tail < sizeof slice; ++tail)
            assert(slice[tail] == 0x5a);
        assert(slice[0] == 0x5a);
    }
    printf("%zu %08x\n", bytes, crc);
    assert(fwrite(full, 1, bytes, stdout) == bytes);
    free(full);
    count = 0;
    assert(!accu_text_export(emit, &count, 0, NULL, 0, &crc) && !crc);
    return 0;
}
'''


class TextExportTests(unittest.TestCase):
    def test_large_text_windows_and_crc(self):
        with TemporaryDirectory() as work:
            path = Path(work)
            (path / "main.c").write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), str(ROOT / "src/text_export.c"),
                            str(ROOT / "src/report.c"), str(path / "main.c"),
                            "-o", str(path / "test")], check=True)
            header, data = subprocess.check_output([path / "test"]).split(b"\n", 1)
        expected = "".join(f"ACCU64/1 SAMPLE {i} {i * 42:08x} {'longer' if i % 2 else 'x'}\n"
                           for i in range(5000)).encode()
        self.assertEqual(data, expected)
        size, crc = header.split()
        self.assertGreater(len(data), 65535)
        self.assertEqual(int(size), len(expected))
        self.assertEqual(int(crc, 16), zlib.crc32(expected))
