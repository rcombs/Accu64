import struct
import unittest
from tools.generate_rdp_tlut_load import reference, seed, source, render
from tools.check_rdp_tlut_load import decode


class TLUTReferences(unittest.TestCase):
    def test_documented_replication_and_untouched_lower_half(self):
        image = reference(2, 0, 256, 0, 256, 0, 0)
        self.assertEqual(image[:1024], [seed(i, 0) for i in range(1024)])
        for entry in range(256):
            expected = source(entry*2, 0)*256+source(entry*2+1, 0)
            self.assertEqual(image[1024+entry*4:1028+entry*4], [expected]*4)

    def test_overflow_wraps_and_nonzero_sl_selects_source(self):
        image = reference(2, 0, 448, 0, 256, 0, 1)
        self.assertEqual(image[0], source(128, 1)*256+source(129, 1))
        shifted = reference(2, 0, 256, 4, 128, 0, 1)
        self.assertEqual(shifted[1024], source(8, 1)*256+source(9, 1))

    def test_source_sector_rounding_and_image_alignment(self):
        image = reference(1, 0, 256, 4, 128, 0, 1)
        self.assertEqual(image[1152:1156], [source(132, 1)*256+source(133, 1)]*4)
        with self.assertRaises(ValueError):
            reference(2, 0, 256, 0, 1, 1, 0)

    def test_generated_data_is_current(self):
        from pathlib import Path
        self.assertEqual(Path('src/rdp/rdp_tlut_load_vectors.inc').read_text(), render())

    def test_decoder_rejects_truncation(self):
        with self.assertRaises(ValueError):
            decode(b'')
        with self.assertRaises(ValueError):
            decode(struct.pack('>8I', 0x52544c31, 1, 2800, 1, 13288, 1, 64, 32)+bytes(96))
