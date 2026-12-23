from pathlib import Path
import unittest
from tools.generate_rdp_ci8_copy import footprint, guard, groups, palette, source, render
from tools.check_rdp_ci8_copy import decode


class CI8CopyReferences(unittest.TestCase):
    def test_generated_data_and_group_sizes(self):
        self.assertEqual(Path('src/rdp/rdp_ci8_copy_vectors.inc').read_text(), render())
        self.assertEqual([len(x) for x in groups()], [48, 64, 48, 48])

    def test_palette_high_bytes_and_partial_tail(self):
        data=b''.join(x.to_bytes(4, 'big') for x in footprint(3, 9, 0, 0, 0, 0))
        expected=bytes(palette(source(i, 0), 0) >> 8 for i in range(9))
        self.assertEqual(data[99:108], expected)
        self.assertEqual(data[:64], b''.join(guard(i, 0).to_bytes(4, 'big') for i in range(16)))

    def test_zero_threshold_accepts_all_and_lookup_type_is_ignored(self):
        self.assertEqual(footprint(1, 17, 0, 0, 0, 1), footprint(1, 17, 1, 0, 0, 1))
        self.assertEqual(footprint(7, 9, 1, 128, 0, 0), footprint(7, 9, 1, 128, 1, 0))

    def test_alpha_threshold_compares_each_palette_high_byte(self):
        full=b''.join(x.to_bytes(4, 'big') for x in footprint(0, 8, 0, 0, 0, 0))
        masked=b''.join(x.to_bytes(4, 'big') for x in footprint(0, 8, 1, 128, 0, 0))
        old=b''.join(guard(i, 0).to_bytes(4, 'big') for i in range(128))
        for at in range(96, 104):
            self.assertEqual(masked[at], full[at] if full[at]>=128 else old[at])

    def test_decoder_rejects_truncation(self):
        with self.assertRaises(ValueError):
            decode(b'')
