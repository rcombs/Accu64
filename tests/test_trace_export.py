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
#include "probe_capture.h"
#include "test_policy.h"
#include <string.h>
static void text(void *p, struct text_chunk *c, accu_text_line line) {
 const char *s=p; size_t n=strlen(s);
 for(size_t i=0;i<n;i+=400) line(c,"%.*s",(int)(n-i<400?n-i:400),s+i);
}
uint32_t test_text_open(const char *s) { return accu_trace_stream_open(NULL,strlen(s),text,(void*)s); }
static const void *boot_capture(unsigned id, size_t *bytes) {
    (void)id;
    *bytes = 4;
    return "BOOT";
}
static const struct accu_test_meta boot_meta = {.capture = boot_capture};
static const struct accu_test boot_test = {.id = 1358, .meta = &boot_meta};
static const struct accu_test other_test = {.id = 123};
const struct accu_test *accu_test_find(unsigned id) { return id == boot_test.id ? &boot_test : NULL; }
int test_failure_capture(void) {
    static _Alignas(64) unsigned char work[0x4000], archive[512];
    accu_trace_storage_init(work, sizeof work, archive, sizeof archive);
    accu_trace_work_begin();
    const void *template = work + 0x2100;
    void *live = accu_trace_work(template, 16);
    if (live != work + 0x100) return 1;
    if (accu_trace_work(template, 16) != work + 0x2100) return 2;
    accu_trace_work_begin();
    if (accu_trace_work(template, 16) != live) return 3;
    size_t bytes = 0;
    char scratch[] = "DATA";
    accu_probe_clear();
    accu_probe_begin();
    accu_probe_capture(124, scratch, 4);
    struct accu_raw_capture raw = accu_probe_current(&other_test);
    if (raw.id != 124 || raw.data != scratch || raw.bytes != 4) return 4;
    struct accu_saved_trace *first = accu_saved_trace_reserve(other_test.id, raw.bytes, false);
    if (!first) return 5;
    memcpy(first->data, raw.data, raw.bytes);
    memset(scratch, 'x', sizeof scratch);
    accu_probe_begin();
    if (accu_probe_current(&other_test).data || accu_probe_data(124, &bytes) != scratch) return 6;
    raw = accu_probe_current(&boot_test);
    if (raw.id != boot_test.id || raw.bytes != 4 || memcmp(raw.data, "BOOT", 4)) return 7;
    if (accu_saved_trace_reserve(boot_test.id, SIZE_MAX, true)) return 8;
    struct accu_saved_trace *second = accu_saved_trace_reserve(boot_test.id, 40, false);
    struct accu_saved_trace *repeat = accu_saved_trace_reserve(other_test.id, 64, false);
    accu_probe_clear();
    if (!second || !repeat || accu_saved_trace_first() != first || first->next != second ||
        second->next != repeat || accu_saved_trace_find(boot_test.id, 0, true) != second ||
        accu_saved_trace_count(other_test.id) != 2 || accu_saved_trace_find(other_test.id, 1, true) != repeat ||
        accu_saved_trace_find(other_test.id, 2, false) ||
        memcmp(first->data, "DATA", 4) || accu_probe_data(124, &bytes)) return 9;
    struct accu_saved_trace *requested = accu_saved_trace_reserve(456, 248, true);
    if (!requested || accu_saved_trace_count(other_test.id) != 1 ||
        accu_saved_trace_find(456, 0, true) || accu_saved_trace_latest(456, false) != requested ||
        requested->previous != second || second->next != requested) return 10;
    if (accu_saved_trace_reserve(457, 168, true) || accu_saved_trace_reserve(457, 168, false) ||
        first->next != second || memcmp(first->data, "DATA", 4)) return 11;
    return 0;
}
int test_failure_verdict(void) {
    struct accu_row row = {.test = &other_test, .result = {ACCU_TIMING_MATCH, 12, 10, 12}};
    if (accu_row_failed(&row)) return 1;
    row.result.value++;
    if (!accu_row_failed(&row)) return 2;
    accu_skip(&row.result, ACCU_SKIP_RUNTIME_CONFIG);
    if (accu_row_failed(&row)) return 3;
    accu_skip(&row.result, ACCU_SKIP_BOOT_DEVICE_STATE);
    if (!accu_row_failed(&row)) return 4;
    row.result.kind = ACCU_EXPECTED_FAULT;
    if (accu_row_failed(&row)) return 5;
    row.result.kind = ACCU_FAULT;
    return accu_row_failed(&row) ? 0 : 6;
}
''')
        library = path / 'trace.so'
        subprocess.run([os.environ.get('CC', 'cc'), '-shared', '-fPIC', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', str(path), '-I', str(ROOT / 'src'),
                        *[str(ROOT / 'src' / n) for n in ('report.c', 'optical_grid.c', 'trace_stream.c',
                                                         'text_export.c', 'datamatrix.c', 'probe_capture.c')],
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

    def test_failure_history_survives_scratch_reuse_and_repeat(self):
        self.assertEqual(self.lib.test_failure_capture(), 0)

    def test_automatic_failure_export_uses_verdict(self):
        self.assertEqual(self.lib.test_failure_verdict(), 0)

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
