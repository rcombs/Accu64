import unittest
from tools.generate_rdp_combiner_inputs import equation,clamp,key_alpha,rgb,case,collections,render,OUTPUT


class CombinerInputReferences(unittest.TestCase):
    def test_fraction_and_coefficient_boundaries(self):
        self.assertEqual(equation(64,0,128,0),32)
        self.assertEqual(equation(64,0,256,0),-64)
        self.assertEqual(equation(64,384,128,0),96)
        self.assertEqual(clamp(equation(64,0,511,0)),0)
        self.assertEqual(case(0,0)['expected'],0xb07537ff)

    def test_key_fractional_width_and_halfway_fixup(self):
        def one(pixel,center,scale,width):
            return key_alpha((pixel,0,0),(center,0,0),(scale,0,0),(width,4095,4095))
        self.assertEqual(one(64,64,255,8),0)
        self.assertEqual(one(64,64,255,16),128)
        self.assertEqual(one(65,64,8,16),136)
        self.assertEqual(one(63,64,8,16),152)
        self.assertEqual(one(255,0,255,4095),255)

    def test_full_input_domains_and_key_predicates(self):
        groups=collections();self.assertEqual([len(v) for _,v in groups],[256]*8+[150,180])
        for _,cases in groups[:2]:self.assertEqual({c['fraction'] for c in cases},set(range(256)))
        for i,k in ((2,'k4'),(4,'k5')):
            self.assertEqual({c[k] for _,cases in groups[i:i+2] for c in cases},set(range(512)))
        for _,cases in groups[-2:]:
            self.assertTrue({c['draw_mask'] for c in cases}<={1,3})
            self.assertTrue(any(c['draw_mask']==1 for c in cases))
            self.assertTrue(any(c['alpha_expected']==c['threshold'] for c in cases))
            for c in cases:
                self.assertEqual(c['draw_mask'],1|(2 if c['alpha_expected']>=min(255,c['threshold']+1) else 0))
                self.assertTrue(0<=c['alpha_expected']<=255)
        self.assertEqual({c['draw_mask'] for _,cases in groups[-2:] for c in cases},{1,3})

    def test_reproducible_original_fixture(self):
        self.assertEqual(OUTPUT.read_text(),render())

    def test_each_width_bit_can_change_a_scored_write(self):
        for bit in range(12):
            contrasts=0
            for _,cases in collections()[-2:]:
                for c in cases:
                    widths=[c['width_'+k] for k in 'rgb']
                    for channel in range(3):
                        alternate=list(widths);alternate[channel]^=1<<bit
                        alpha=key_alpha(rgb(c['prim']),rgb(c['center']),rgb(c['scale']),alternate)
                        mask=int(alpha>=c['threshold'])|(2 if alpha>=min(255,c['threshold']+1) else 0)
                        contrasts+=mask!=c['draw_mask']
            self.assertGreater(contrasts,0,bit)
