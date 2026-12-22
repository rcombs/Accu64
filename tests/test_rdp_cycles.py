import unittest
from tools.generate_rdp_cycles import lod,texture,expected,case,collections,OUTPUT,render


class RDPCycleReferences(unittest.TestCase):
    def test_manual_mip_selection_and_wrap(self):
        self.assertEqual(lod(48,0,7,0,0,2),(2,3,128))
        self.assertEqual(lod(240,0,7,0,0,2),(4,5,224))
        self.assertEqual(lod(4096,0,3,0,0,6),(1,1,255))
        self.assertEqual(lod(16,0,7,0,0,7),(7,7,0))

    def test_detail_sharpen_and_minimum(self):
        self.assertEqual(lod(16,0,7,0,1,7),(7,0,-128))
        self.assertEqual(lod(16,0,7,31,1,7),(7,0,-8))
        self.assertEqual(lod(16,0,7,0,2,7),(7,0,128))
        self.assertEqual(lod(48,0,7,0,2,7),(0,1,128))
        self.assertEqual(lod(-32,0,7,0,1,0),(0,1,-8))
        self.assertEqual(lod(32,0,7,0,1,0),(0,1,0))

    def test_spatial_routing_and_alpha_tags(self):
        c=case(kind=3,spatial=1,tile=7,route=0)
        self.assertEqual(expected(c,0),(78,)*3)
        c['route']=3
        self.assertEqual(expected(c,0),(29,)*3)
        c['route']=1;c['alpha']=1
        self.assertEqual(expected(c,0),(55,)*3)
        for p in (0,1):
            for alpha in (0,1):
                self.assertEqual(len({(texture(0,y,p,0)>>(0 if alpha else 8))&255 for y in range(8)}),8)

    def test_complete_fixed_workloads_and_reproduction(self):
        self.assertEqual([len(v) for _,v in collections()],[144]*7+[171,48,48])
        for name,cases in collections():
            for c in cases:
                self.assertTrue(0<=c['tile0']<8 and 0<=c['tile1']<8,(name,c))
                for x in range(8):self.assertTrue(all(0<=v<=255 for v in expected(c,x)),c)
        self.assertEqual(OUTPUT.read_text(),render())
