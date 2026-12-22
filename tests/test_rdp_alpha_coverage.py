import unittest
from tools.generate_rdp_alpha_coverage import (SHAPES,REPRESENTATIVES,FULL,ONE,AA,IR,FORCE,COMPARE,TIMES,SELECT,
    PAIR,alpha_coverage,stored_coverage,modes,vector,coverage_groups,numeric_groups,render,ROOT)


class AlphaCoverageReferences(unittest.TestCase):
    def test_grid_and_all_count_gate_classes(self):
        self.assertEqual(SHAPES[FULL][6:],(8,1))
        self.assertEqual(SHAPES[ONE][6:],(1,1))
        self.assertEqual(SHAPES[-2][6:],(7,0))
        self.assertEqual(SHAPES[-1][6:],(7,1))
        classes={s[6:] for s in SHAPES}
        self.assertEqual(classes,{(0,0),(8,1)}|{(c,b) for c in range(1,8) for b in (0,1)})
        self.assertEqual({SHAPES[i][6:] for i in REPRESENTATIVES},classes)

    def test_coverage_storage_and_image_read_fallback(self):
        self.assertEqual([stored_coverage(d,True,3,5) for d in range(4)],[7,0,7,5])
        self.assertEqual(stored_coverage(0,False,3,5),2)
        self.assertEqual(stored_coverage(0,False,0,5),7)
        read=vector(1,0,memory=0x7195cb00,som=modes(dest=1))
        bypass=vector(1,0,memory=0x7195cb00,som=modes(dest=1,ir=False))
        self.assertEqual(read['expected0'],0)
        self.assertEqual(bypass['expected0'],0xe0)

    def test_alpha_expansion_and_original_sample_gate(self):
        self.assertEqual(alpha_coverage(255,8,TIMES),(255,8))
        self.assertEqual(alpha_coverage(254,8,TIMES),(254,7))
        self.assertEqual(alpha_coverage(0,1,SELECT),(32,1))
        on=vector(3,0,prim=0,mode=PAIR,som=modes(dest=1,times=True,compare=True))
        off=vector(3,0,prim=0,mode=PAIR,som=modes(aa=False,dest=1,times=True,compare=True))
        self.assertEqual(on['expected0'],on['memory'])
        self.assertEqual(off['expected0'],0)
        self.assertEqual(off['expected1'],off['memory'])

    def test_blender_five_bit_weights_and_opaque_bypass(self):
        fog=vector(5,0,prim=0xd52595ff,fog=0x29e749ff,som=modes(first=(0,1,1,0)))
        pixel=vector(5,0,prim=0xd52595ff,fog=0x29e749ff,som=modes(first=(0,0,1,0)))
        self.assertEqual(fog['expected0'],0xd12896e0)
        self.assertEqual(pixel['expected0'],0xd52595e0)
        normal=numeric_groups()[-2][1][0]
        self.assertEqual(normal['expected0'],0x3f20bf20)
        # A zero numerator does not make the hardware divider exact at an
        # arbitrary denominator. Keep coverage controls on a known divisor.
        with self.assertRaises(AssertionError):
            vector(2,0,shape=ONE,som=modes(force=False))

    def test_source_domains_and_constant_command_capacity(self):
        a=coverage_groups();b=numeric_groups()
        self.assertEqual([len(v) for _,v in a],[236]+[256]*5+[224]*8+[256])
        self.assertEqual([len(v) for _,v in b],[256,192,192,256,256,192,256,192,256])
        for _,cases in a+b:
            self.assertLessEqual(len(cases),256)
            for c in cases:
                self.assertTrue(0<=c['shape']<102)
                self.assertFalse((c['mode']&2) and (c['mode']&4))
                self.assertTrue(0<=c['depth']<=65535)
                self.assertTrue(0<=c['alpha_expected']<=255)
        self.assertEqual({c['prim']&255 for c in b[-1][1]},set(range(256)))
        self.assertEqual({c['prim']&255 for c in b[-3][1]},set(range(256)))

    def test_original_fixture_reproduction(self):
        for name,text in render().items():self.assertEqual((ROOT/name).read_text(),text)
