import unittest
from tools.generate_mult_stress import MASK,FACTOR,INCREMENT,STARTS,OUTPUT,advance,reference,render


class MultStressReference(unittest.TestCase):
    def test_affine_skip_matches_sequential_rng(self):
        for seed in (2,65521,MASK,0):
            value=seed
            for i in range(1025):
                self.assertEqual(advance(seed,i),value)
                value=(value*FACTOR+INCREMENT)&MASK
            self.assertEqual(advance(advance(seed,333248),666752),advance(seed,1000000))

    def test_shift_add_matches_signed_integer_model(self):
        values=[0,1,MASK,0x8000000000000000,0x3ffffffff,0x400000000,0x7ffffffff,0x800000000]
        values += [advance(65521,i) for i in range(128)]
        for a in values:
            for b in values:
                signed_b=b&((1<<35)-1)
                if signed_b&(1<<34):signed_b-=1<<35
                product=(a*signed_b)&MASK
                def word(x):
                    x&=0xffffffff
                    return (x-(1<<32) if x>>31 else x)&MASK
                self.assertEqual(reference(a,b),(word(product>>32),word(product)))

    def test_original_hardware_examples(self):
        self.assertEqual(reference(0x4f765dcdc4665527,0xdaeec82f72a7945a),
                         (0x6c224b68,0x1fa57bb6))
        self.assertEqual(reference(0x100000003,0x400000003),
                         (0xfffffffffffffff7,9))

    def test_compact_windows_and_generated_seeds(self):
        self.assertEqual(OUTPUT.read_text(),render())
        self.assertEqual(len(STARTS),4)
        self.assertEqual(STARTS[-1]+256,1000000)
        self.assertTrue(all(a+256<=b for a,b in zip(STARTS,STARTS[1:])))
