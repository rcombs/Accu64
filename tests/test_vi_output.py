import struct
import unittest
from tools.check_vi_output import decode,source_pixel,framebuffer_rgb,SIZE,WORDS


class ViOutputPacket(unittest.TestCase):
    def test_source_export_ignores_rgba32_coverage_and_selects_checkpoint(self):
        d={'width':1,'height':1,'bpp':32,'source':[[0]*16+[0x123456e0],[0]*16+[0x87654300]]}
        self.assertEqual(framebuffer_rgb(d),bytes.fromhex('123456'))
        self.assertEqual(framebuffer_rgb(d,1),bytes.fromhex('876543'))

    def test_source_export_expands_both_rgba16_pixels(self):
        d={'width':2,'height':1,'bpp':16,'source':[[0]*16+[0xf82107c6],[]]}
        self.assertEqual(framebuffer_rgb(d),bytes.fromhex('ff008400ff18'))

    def packet(self):
        p=bytearray(SIZE)
        struct.pack_into('>16I',p,0,0x564f5331,1,2700,0,160,60,16,0,0,0x3002,0,1,WORDS,0,0,0)
        return p

    def test_layout_and_all_source_words_retained(self):
        p=self.packet();struct.pack_into('>I',p,38900,0x12345678);struct.pack_into('>I',p,77428,0x87654321)
        d=decode(p)
        self.assertEqual((d['source'][0][-1],d['source'][1][-1]),(0x12345678,0x87654321))
        self.assertEqual(len(d['source'][0]),WORDS)

    def test_reject_truncation_and_command_overflow(self):
        p=self.packet()
        with self.assertRaises(ValueError):decode(p[:-1])
        struct.pack_into('>I',p,40,1);struct.pack_into('>I',p,77432+40,129)
        with self.assertRaises(ValueError):decode(p)

    def test_retained_packet_interleaves_data_and_auxiliary(self):
        p=self.packet()+bytearray(2056)
        p[:4]=b'VRB1'
        struct.pack_into('>128I',p,SIZE+4+2*512,*range(128))
        d=decode(p)
        self.assertEqual(d['retained_words'],[i for i in range(64) if i%4<2])
        self.assertEqual(d['banks']['stopped'][-1],127)
        self.assertEqual(len(d['source'][0]),WORDS)
        with self.assertRaises(ValueError):decode(p[:SIZE])

    def test_window_packet_has_no_rdp_command_lists_or_pixels(self):
        p=bytearray(2428)
        struct.pack_into('>16I',p,0,0x56485732,1,2707,0x200,736,240,32,3,73,0x3303,0,1,736*248,300,0,0)
        struct.pack_into('>4I',p,216+36,200<<16|600,0,0,512<<16|1024)
        d=decode(p)
        self.assertEqual(d['window'],dict(start=200,end=600,dx=1024,offset=512,tag=73,pattern=0,hashes=(0,0)))
        self.assertEqual(len(d['banks']['restored']),128)
        with self.assertRaises(ValueError):framebuffer_rgb(d)
        with self.assertRaises(ValueError):decode(p[:-1])
        struct.pack_into('>I',p,40,1)
        with self.assertRaises(ValueError):decode(p)

    def test_visible_coverage_and_destructive_hidden_bit_witness(self):
        self.assertEqual([source_pixel(20*c+10,6,32)&255 for c in range(8)],[c*32 for c in range(8)])
        self.assertEqual([source_pixel(20*c+10,6,16)&1 for c in range(8)],[0]*4+[1]*4)
        self.assertEqual([source_pixel(20*c+10,6,16,True)>>11 for c in range(8)],[3,7,11,15,19,23,27,31])
        self.assertEqual(source_pixel(10,6,32,True),0x1f1f1fe0)

    def test_source_contrasts(self):
        self.assertEqual(source_pixel(0,8,32)>>8,0)
        self.assertEqual(source_pixel(0,38,32)>>8,0xffffff)
        self.assertEqual(source_pixel(0,40,32)>>8,0xff0000)
        self.assertEqual(source_pixel(0,49,32)>>8,0xe0e0e0)
        self.assertEqual(source_pixel(1,56,32)>>8,0xe0e0e0)

    def test_all_capture_identity_codes_are_distinct(self):
        codes=set()
        for test_id in range(2700,2708):
            for profile in range(16):
                code=sum(bool(source_pixel(c*20+10,1,32,test_id=test_id,profile=profile)>>8)<<c for c in range(8))
                self.assertEqual(code,128|(test_id-2700)|(profile<<3))
                codes.add(code)
        self.assertEqual(len(codes),128)

    def test_initial_taller_calibration_packet_remains_decodable(self):
        p=bytearray(189816)
        struct.pack_into('>16I',p,0,0x564f5331,1,2704,0,160,120,32,0,0,0x3003,0,1,19232,0,0,0)
        d=decode(p)
        self.assertEqual(len(d['source'][0]),19232)
