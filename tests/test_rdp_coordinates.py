import unittest
from tools.generate_rdp_coordinates import coordinate,address,blend,texel,transforms,filters,filter_edges,render,OUTPUT


class TextureCoordinateReference(unittest.TestCase):
    def test_mask_mirror_and_manual_clamp_example(self):
        self.assertEqual([address(i,2,True) for i in range(8)],[0,1,2,3,3,2,1,0])
        actual=[address(coordinate(i*32,0,44,0,True,2)>>5,2,True) for i in range(16)]
        self.assertEqual(actual,[0,1,2,3,3,2,1,0,0,1,2,3,3,3,3,3])
        self.assertEqual(address(-1,3,False),7)
        self.assertEqual(address(-1,3,True),0)

    def test_shift_sign_overflow_and_fractional_origin(self):
        self.assertEqual(coordinate(-33,0,28,1,False,3),-17)
        self.assertEqual(coordinate(0x7001,0,28,13,True,3),0)
        self.assertEqual(coordinate(3,0,28,11,False,3),96)
        self.assertEqual(coordinate(48,5,25,0,False,3),8)
        self.assertEqual(coordinate(25*8,5,25,0,True,3),160)
        self.assertEqual(coordinate(-1,0,28,0,False,0),0)

    def test_three_point_planes_and_center_average(self):
        self.assertEqual(blend(0,64,128,255,0,0,1),0)
        self.assertEqual(blend(0,64,128,255,8,8,1),48)
        self.assertEqual(blend(0,64,128,255,24,24,1),176)
        self.assertEqual(blend(0,64,128,255,16,16,1),96)
        self.assertEqual(blend(0,64,128,255,16,16,2),112)
        for mode in (1,2):
            self.assertEqual(blend(17,17,17,17,31,1,mode),17)

    def test_workload_coverage_and_reproduction(self):
        self.assertEqual(len(transforms()),177)
        self.assertEqual(len(filters()),162)
        self.assertEqual(len(filter_edges()),144)
        for pattern in (0,1):
            self.assertEqual(len({texel(x,y,pattern) for x in range(8) for y in range(8)}),64)
        for axis in ("s","t"):
            self.assertEqual({c[axis+"shift"] for c in transforms() if c["kind"]==3},set(range(16)))
        for c in transforms()+filters()+filter_edges():
            for x in range(8):
                for y in range(2):
                    for axis,step in (("s",x),("t",y)):
                        value=c[axis]+((step*c["dsdx" if axis=="s" else "dtdy"])>>5)
                        value=coordinate(value,c[axis+"l"],c[axis+"h"],c[axis+"shift"],
                                         c[axis+"clamp"],c[axis+"mask"])>>5
                        value=address(value,c[axis+"mask"],c[axis+"mirror"])
                        self.assertTrue(0<=value<8,(c,axis,value))
        self.assertEqual(OUTPUT.read_text(),render())
