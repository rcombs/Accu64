"""Check fixture CRC wire bytes against the independent standard-library CRC."""
from pathlib import Path
import os
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "si/si_fixture_data.h"
#include <stdio.h>
int main(void) {
    si_fixture_init();
    printf("%08lx\n", (unsigned long)si_fixture_crc32((const uint8_t *)"123456789", 9));
    for (unsigned length = 12; length <= 60; length += 48)
        for (unsigned port = 0; port < 4; ++port)
            for (unsigned seq = 65534; seq <= 65536; ++seq) {
                uint8_t data[60];
                si_fixture_fill(data, length, port, (uint16_t)seq);
                printf("%u %u %u ", length, port, (uint16_t)seq);
                for (unsigned i = 0; i < length; ++i) printf("%02x", data[i]);
                puts("");
            }
}
'''


class FixtureDataTest(unittest.TestCase):
    def test_wire_crc_and_sequence_wrap(self):
        with TemporaryDirectory() as temp:
            work = Path(temp)
            (work / 'check.c').write_text(PROGRAM)
            subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra',
                            '-Werror', '-I', str(ROOT / 'src'), str(work / 'check.c'),
                            '-o', str(work / 'check')], check=True)
            lines = subprocess.check_output([work / 'check'], text=True).splitlines()
        self.assertEqual(lines[0], 'cbf43926')
        seen = set()
        for line in lines[1:]:
            length, port, sequence, raw = line.split()
            data = bytes.fromhex(raw)
            self.assertEqual(len(data), int(length))
            self.assertEqual(int.from_bytes(data[:2], 'big'), int(sequence))
            self.assertEqual(int.from_bytes(data[-4:], 'big'), zlib.crc32(data[:-4]))
            self.assertNotIn(data, seen)
            seen.add(data)
        self.assertEqual(len(seen), 24)
