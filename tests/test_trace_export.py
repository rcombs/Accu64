"""Whole-export compression and transport-independent optical round trips."""
import ctypes
import os
from pathlib import Path
import random
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import decode, decode_video
from tools.optical_recovery import RepeatedGrid
from test_optical_grid import GRAPHICS_STUB
try:
    from PIL import Image
except ImportError:
    Image = None
try:
    import zxingcpp
except ImportError:
    zxingcpp = None
ROOT = Path(__file__).resolve().parents[1]


class TraceExportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = TemporaryDirectory()
        cls.addClassCleanup(cls.work.cleanup)
        path = Path(cls.work.name)
        (path / 'libdragon.h').write_text(GRAPHICS_STUB)
        (path / 'bridge.c').write_text('''#include "trace_stream.h"
#include <string.h>
static void text(void *p, struct text_chunk *c, accu_text_line line) {
 const char *s=p; size_t n=strlen(s);
 for(size_t i=0;i<n;i+=400) line(c,"%.*s",(int)(n-i<400?n-i:400),s+i);
}
uint32_t test_text_open(const char *s) { return accu_trace_stream_open(NULL,strlen(s),text,(void*)s); }
''')
        library = path / 'trace.so'
        subprocess.run([os.environ.get('CC', 'cc'), '-shared', '-fPIC', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', str(path), '-I', str(ROOT / 'src'),
                        *[str(ROOT / 'src' / n) for n in ('report.c', 'optical_grid.c', 'trace_stream.c', 'text_export.c', 'datamatrix.c')],
                        str(path / 'bridge.c'), '-o', str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.accu_trace_stream_open.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]
        cls.lib.accu_trace_stream_open.restype = ctypes.c_uint32
        cls.lib.test_text_open.argtypes = [ctypes.c_void_p]
        cls.lib.test_text_open.restype = ctypes.c_uint32
        cls.lib.accu_trace_stream_read.argtypes = [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_size_t]
        cls.lib.accu_trace_stream_packet.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p,
                                                    ctypes.c_uint32, ctypes.c_uint, ctypes.c_uint32]
        cls.lib.accu_grid_fit.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_bool]
        cls.lib.accu_draw_grid.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint, ctypes.c_bool]
        cls.lib.accu_datamatrix.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t]
        cls.lib.accu_datamatrix.restype = ctypes.c_bool
        cls.addClassCleanup(cls.lib.accu_trace_stream_close)

    def packets(self, raw, text=False):
        length = self.lib.test_text_open(raw) if text else self.lib.accu_trace_stream_open(raw, len(raw), None, None)
        output = []
        data = ctypes.create_string_buffer(136)
        for page in range((length + 135) // 136):
            packet = ctypes.create_string_buffer(200)
            self.lib.accu_trace_stream_read(page * 136, data, 136)
            before = data.raw
            # The second framebuffer's redraw must not disturb the sequential encoder.
            self.lib.accu_trace_stream_read(page * 136, data, 136)
            self.assertEqual(data.raw, before)
            self.lib.accu_trace_stream_packet(packet, 1497, data, len(raw), page, zlib.crc32(raw))
            output.append(packet.raw)
        return output

    def reassemble(self, packets, raw):
        with TemporaryDirectory() as work:
            c = decode_video.Collector()
            for packet in packets:
                c.add(decode.decode(packet), 0)
            result, = c.trace_report(Path(work))
            self.assertTrue(result['complete'], result)
            self.assertEqual(Path(result['file']).read_bytes(), raw)
            return result

    def test_whole_stream_compression_raw_fallback_and_seek(self):
        rng = random.Random(1497)
        block = bytes(rng.getrandbits(8) for _ in range(32768))
        samples = [bytes(14000), b'abcd' * 5000, block, block * 6,
                   (bytes(rng.getrandbits(8) for _ in range(110000)) + bytes(18000)) * 2]
        for raw in samples:
            packets = self.packets(raw)
            result = self.reassemble(packets, raw)
            self.assertTrue(all(33 + p[6] <= 172 for p in packets))
            if raw == block * 6:
                self.assertLess(result['encoded_bytes'], len(raw) // 2)
            if len(raw) > 250000:
                self.assertGreater(result['encoded_bytes'], 65536)
                self.assertEqual(result['encoding'], 'lz')
                encoded = b''.join(bytes.fromhex(decode.decode(p)['payload']) for p in packets)
                for offset in [len(encoded)-200, 0, len(encoded)//2, 10]:
                    data = ctypes.create_string_buffer(200)
                    self.lib.accu_trace_stream_read(offset, data, 200)
                    self.assertEqual(data.raw, encoded[offset:offset+200])
                # A read larger than the redraw cache must invalidate its old window.
                data = ctypes.create_string_buffer(5000)
                self.lib.accu_trace_stream_read(1000, data, 5000)
                self.assertEqual(data.raw, encoded[1000:6000])
                data = ctypes.create_string_buffer(100)
                self.lib.accu_trace_stream_read(5900, data, 100)
                self.assertEqual(data.raw, encoded[5900:6000])
        self.assertEqual(self.reassemble(self.packets(block), block)['encoding'], 'raw')
        for malformed in (b'\x80\0\0', b'\x80\0\x01', b'\x7f\0', b'\xff'):
            with self.assertRaises(ValueError):
                decode.inflate_trace(malformed, 140)

    def test_text_source_is_compressed_without_a_transcript_buffer(self):
        raw = b'ACCU64/1 TRACE 1 1010 1 OBSERVED 00000000\n' * 2000
        result = self.reassemble(self.packets(raw, text=True), raw)
        self.assertLess(result['encoded_bytes'], len(raw) // 10)

    @unittest.skipIf(Image is None, 'Install Pillow for optical tests')
    def test_packed_hue_and_mono_round_trip(self):
        rng = random.Random(64)
        raw = bytes(rng.getrandbits(8) for _ in range(7000))
        packets = self.packets(raw)
        for hue, stride in [(True, 14), (False, 7)]:
            collector = decode_video.Collector()
            for first in range(0, len(packets), stride):
                window = b''.join(packets[first:first+stride])
                count = min(stride, len(packets)-first)
                self.assertEqual(self.lib.accu_grid_fit(window, count, hue), count)
                frame = ctypes.create_string_buffer(bytes((9,20,32))*320*240)
                self.lib.accu_draw_grid(frame, window, count, hue)
                image = Image.frombytes('RGB',(320,240),frame.raw[:320*240*3])
                planes = tuple(c.tobytes() for c in image.convert('YCbCr').split())
                pages = decode.packed_optical_pages(planes,320,240)
                self.assertEqual(len(pages),count)
                for page in pages: collector.add(page,0)
                if not first:
                    votes=[]; offsets,payload=decode.optical_grid.unpack(planes,320,240,votes=votes)
                    repeated=RepeatedGrid();repeated.add(offsets,payload,votes,0);repeated.add(offsets,payload,votes,.05)
                    self.assertEqual(repeated.pages(),pages)
            self.assertTrue(collector.trace_report(None)[0]['complete'])

    @unittest.skipIf(Image is None or zxingcpp is None, 'Install Pillow and zxing-cpp for optical tests')
    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "requires FFmpeg")
    def test_photos_and_videos_reassemble(self):
        rng=random.Random(64)
        for dm in (False,True):
            raw=bytes(rng.getrandbits(8) for _ in range(800 if dm else 7000))
            packets=self.packets(raw);frames=[];stride=1 if dm else 14
            for first in range(0,len(packets),stride):
                count=min(stride,len(packets)-first)
                if dm:
                    packet=packets[first]; size=33+packet[6]; modules=ctypes.create_string_buffer(48*48)
                    self.assertTrue(self.lib.accu_datamatrix(modules,packet,size))
                    symbol=Image.frombytes('L',(48,48),bytes(0 if n else 255 for n in modules.raw))
                    image=Image.new('RGB',(320,240),'white')
                    image.paste(symbol.resize((192,192),Image.Resampling.NEAREST),(64,32))
                    self.assertEqual(decode.photograph(image),decode.decode(packet))
                else:
                    frame=ctypes.create_string_buffer(bytes((9,20,32))*320*240)
                    self.lib.accu_draw_grid(frame,b''.join(packets[first:first+count]),count,True)
                    image=Image.frombytes('RGB',(320,240),frame.raw[:320*240*3])
                frames.extend([image.tobytes()]*3)
            with TemporaryDirectory() as work:
                path=Path(work);video=path/'trace.mkv'
                subprocess.run(['ffmpeg','-v','error','-f','rawvideo','-pixel_format','rgb24','-video_size','320x240',
                                '-framerate','10','-i','-','-c:v','ffv1',str(video)],input=b''.join(frames),check=True)
                result=decode_video.decode_video(video,10,trace_dir=path/'decoded',recover=not dm,datamatrix=dm)
                self.assertTrue(result['traces'][0]['complete'],result)
                self.assertEqual(Path(result['traces'][0]['file']).read_bytes(),raw)
