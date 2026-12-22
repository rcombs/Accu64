import unittest
from tools.generate_rdp_texture_formats import expand,rgba16,palette,decode_palette,vector,render,OUTPUT,FORMATS


class TextureFormatReferences(unittest.TestCase):
    def test_component_replication(self):
        self.assertEqual([expand(x,3) for x in range(8)],[0,36,73,109,146,182,219,255])
        self.assertEqual(expand(8,4),136)
        self.assertEqual(expand(16,5),132)
        self.assertEqual(rgba16(0xf801),0xff0000ff)
        self.assertEqual(rgba16(0x07c0),0x00ff0000)
        self.assertEqual(rgba16(0x003f),0x0000ffff)

    def test_intensity_alpha_and_native_bytes(self):
        i4=vector(2,0)
        self.assertEqual(i4["source"][:4],bytes.fromhex("01234567"))
        self.assertEqual(i4["source"][8:12],bytes.fromhex("89abcdef"))
        self.assertEqual(i4["expected"][1],0x11111111)
        ia4=vector(4,0)
        self.assertEqual(ia4["expected"][4],0x49494900)
        self.assertEqual(ia4["expected"][5],0x494949ff)
        self.assertEqual(vector(1,0)["source"][:4],bytes.fromhex("0010df08"))

    def test_palette_banks_and_independent_alpha(self):
        self.assertNotEqual(decode_palette(1,3),decode_palette(1,83))
        self.assertEqual(palette(2,0),0x1307)
        self.assertEqual(decode_palette(2,0),0x13131307)
        self.assertEqual(len({palette(2,i) for i in range(256)}),256)
        self.assertEqual(vector(8,0)["expected"][3],decode_palette(1,83))
        self.assertEqual(vector(12,0)["expected"][-1],decode_palette(2,255))

    def test_exact_yuv_conversion_and_layout(self):
        v=vector(13,0)
        self.assertEqual(v["source"][:4],bytes((96,80,160,87)))
        self.assertEqual(v["expected"][:2],[0x705030ff,0x775737ff])
        self.assertEqual(v["width"],16)
        self.assertEqual(v["line"],2)
        self.assertEqual(vector(1,0)["line"],2)
        self.assertEqual(vector(0,0)["line"],2)
        # The fixed-point filter uses odd coefficients 2*K+1 with rounding.
        # These deliberately small UV offsets agree exactly with the simple
        # integer reference, including negative chroma and both source rows.
        for pattern in (0,1):
            v=vector(13,pattern)
            for y in range(2):
                for x in range(8):
                    offset=y*v["stride"]+(x&~1)*2
                    u,y0,vv,y1=v["source"][offset:offset+4]
                    yy=y1 if x&1 else y0
                    u-=128;vv-=128
                    r=yy+((257*vv+128)>>8)
                    g=yy+((u+vv+128)>>8)
                    b=yy+((257*u+128)>>8)
                    self.assertEqual(v["expected"][y*8+x]>>8,r<<16|g<<8|b)
        self.assertEqual(len(FORMATS),14)
        self.assertEqual(OUTPUT.read_text(),render())
