import unittest
from tools.generate_rdp_combiner_precision import signed9,expand,equation,clamp,templates,TARGETS,ALPHA_TARGETS,collections,render,OUTPUT


class CombinerPrecisionReferences(unittest.TestCase):
    def test_nine_bit_expansion_and_saturation(self):
        self.assertEqual([signed9(i) for i in (255,256,511,512)],[255,-256,-1,0])
        self.assertEqual([expand(i) for i in (-255,-129,-128,-1,255,256,383,384,511)],[257,383,-128,-1,255,256,383,-128,-1])
        self.assertEqual([clamp(i) for i in (-255,-129,-128,-1,0,255,256,383,384,511)],[255,255,0,0,0,255,255,255,0,0])

    def test_fixed_point_rounding_controls(self):
        self.assertEqual(equation(1,0,127,0),0)
        self.assertEqual(equation(1,0,128,0),1)
        self.assertEqual(equation(0,1,128,0),0)
        self.assertEqual(equation(0,1,129,0),-1)
        self.assertEqual(equation(256,0,255,256),511)
        self.assertEqual(equation(0,256,255,0),-255)

    def test_intermediate_slot_signs_differ_from_early_clamp(self):
        self.assertEqual(equation(384,0,128,0),-64)
        self.assertEqual(equation(clamp(384),0,128,0),0)
        self.assertEqual(equation(64,0,256,0),-64)
        self.assertEqual(equation(64,0,clamp(256),0),64)
        self.assertEqual(equation(0,0,0,511),-1)

    def test_all_boundaries_and_fixture_reproduction(self):
        for alpha in (False,True):self.assertEqual(set(templates(alpha)),set(ALPHA_TARGETS if alpha else TARGETS))
        groups=collections();self.assertEqual([len(v) for _,v in groups],[192]*7)
        for name,cases in groups[1:]:
            if name=='rcp_combined_alpha':actual={c['alpha0'] for c,_ in cases}
            else:actual={c['raw0r'] for c,_ in cases}
            self.assertTrue(set(ALPHA_TARGETS if name=='rcp_combined_alpha' else TARGETS)<=actual,name)
        for name,cases in groups[:-1]:
            for c,_ in cases:
                self.assertNotEqual(c['b0']&3,2,name)  # RGB B=6 is KEYCENTER, not ONE.
                self.assertNotEqual(c['b1']&3,2,name)
        alpha_cases=groups[-1][1]
        self.assertTrue(any(clamp(c['raw1r'])!=clamp(equation(c['prim']>>24,c['env']>>24,
                             clamp(c['alpha0']),c['env']>>24)) for c,_ in alpha_cases))
        self.assertEqual(OUTPUT.read_text(),render())
