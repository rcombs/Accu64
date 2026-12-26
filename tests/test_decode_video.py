"""Video collection must not silently merge batches or conflicting captures."""

import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import zlib

from tools import decode, decode_video, optical_calibration, optical_neighbors
from tools.optical_phase import average_frames, opposite_pair
from tools.optical_recovery import RepeatedGrid, _recover_packet


def packet(page=0, pages=1, generation=1, ids=(1,)):
    data = decode.HEADER.pack(b"AC64", 1, len(ids), page, pages, generation)
    data += b"".join(decode.RECORD.pack(i, 1, 42, 42, 42) for i in ids)
    return (data + struct.pack(">I", zlib.crc32(data))).ljust(200, b"\0")


def frame(data, sx=1, sy=1, px=0, py=0, *, extra_grids=()):
    width, height = 320 * sx + px * 2, 240 * sy + py * 2
    image = bytearray(width * height)
    packets = [data] if isinstance(data, (bytes, bytearray)) else data
    for top, data in extra_grids or [(178 - 52 * (len(packets) - i - 1), p)
                                     for i, p in enumerate(packets)]:
        for y in range(top - 2, top + 50):
            for x in range(8, 312):
                white = x < 10 or x >= 310 or y < top or y >= top + 48
                if not white:
                    bit = (y - top) // 3 * 100 + (x - 10) // 3
                    white = bool(data[bit // 8] & (0x80 >> (bit % 8)))
                if white:
                    for dy in range(sy):
                        start = (py + y * sy + dy) * width + px + x * sx
                        image[start:start + sx] = b"\xff" * sx
    return decode_video.GrayFrame(bytes(image), width, height)


def trace_packets(raw, test_id=1505):
    chunks = [raw[i:i + 178] for i in range(0, len(raw), 178)]
    for index, chunk in enumerate(chunks):
        data = struct.pack(">4sBBHHHHI", b"AT64", 1, len(chunk), index,
                           len(chunks), test_id, len(raw), zlib.crc32(raw)) + chunk
        yield (data + struct.pack(">I", zlib.crc32(data))).ljust(200, b"\0")


class VideoDecodeTests(unittest.TestCase):
    def test_phase_pair_cancels_opposite_brightness_stripes(self):
        samples = [(55, 85, 105, 135), (42, 98, 92, 148),
                   (85, 55, 135, 105), (98, 42, 148, 92)]
        a, b = opposite_pair(samples)
        self.assertNotEqual(a, b)
        p = (bytes(samples[a]),) * 3
        q = (bytes(samples[b]),) * 3
        self.assertEqual(average_frames(p, q)[0], bytes((70, 70, 120, 120)))
        self.assertIsNone(opposite_pair([samples[0]] * 3))

    def test_neighbor_model_keeps_a_tinted_black_edge_black(self):
        black = (0, 128, 128)
        purple = (24, 157, 168)
        refs = [black, purple]
        vertical = optical_neighbors._blended_colors(refs, 1)
        horizontal = optical_neighbors._blended_colors(refs, .65)

        def sample(x, y, across, down):
            return vertical[0][1] if y > 0 else black

        costs, _ = optical_neighbors._half_costs(sample, 0, 0, -1, (0, 0, 1),
                                                refs, horizontal, vertical)
        self.assertEqual(costs[0], 0)
        self.assertGreater(costs[1], costs[0])

    def test_repeated_hue_grid_recovers_complementary_damage(self):
        original = packet(pages=2)
        samples = RepeatedGrid()
        for second, damaged_byte in enumerate((20, 21)):
            payload = bytearray(b"\0\x02" + original)
            payload[damaged_byte] ^= 1
            votes = [tuple(int(candidate == (byte >> shift & 15)) for candidate in range(16))
                     for byte in payload for shift in (4, 0)]
            with self.assertRaisesRegex(ValueError, "checksummed"):
                decode.packed_payload_pages([2], payload)
            if second:
                self.assertTrue(samples.same_screen([2], payload))
            samples.add([2], payload, votes, second)
        self.assertEqual(samples.pages(), [decode.decode(original)])
        self.assertFalse(samples.same_screen([2], b"\0\x02" + packet(page=1, pages=2)))

    def test_recovery_uses_timing_prefix_seen_in_other_words(self):
        header = decode.HEADER.pack(b"AC64", 1, 1, 0, 1, 1)
        body = header + decode.RECORD.pack(1, 3, 4303, 4302, 4304)
        original = body + struct.pack(">I", zlib.crc32(body))
        damaged = bytearray(original)
        damaged[decode.HEADER.size + 5] ^= 2
        votes = [[(byte >> shift & 15, 1)] for byte in damaged for shift in (4, 0)]
        self.assertIsNone(_recover_packet(damaged, votes, len(header)))
        self.assertEqual(_recover_packet(damaged, votes, len(header), redundant=True), decode.decode(original))

    def test_automatic_grid_with_nonuniform_scaling_and_padding(self):
        expected = decode.decode(packet())
        for image in (frame(packet()), frame(packet(), 3, 2, 40, 20)):
            results = []
            for grid in decode_video.grid_candidates(image):
                try:
                    results.append(decode_video.decode_frame(image, grid))
                except ValueError:
                    pass
            self.assertIn(expected, results)

    def test_bad_crc_is_rejected(self):
        bad = bytearray(packet())
        bad[20] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode_video.decode_frame(frame(bad), (10, 178, 3, 3))

    def test_stacked_grid_sampling(self):
        pages = [packet(page=i, pages=4, ids=(i + 1,)) for i in range(4)]
        expected = [decode.decode(page) for page in pages]
        self.assertEqual(decode.optical_pages(frame(pages)), expected)
        scaled = frame(pages, 3, 2, 40, 20)
        self.assertEqual(decode.optical_pages(scaled, 70, 64, 9, 6), expected)
        pages[0] = packet(generation=2, pages=4)
        with self.assertRaisesRegex(ValueError, "generation"):
            decode.optical_pages(frame(pages))

    @unittest.skipIf(optical_calibration.np is None, "requires NumPy")
    def test_hue_calibration_validates_the_whole_trace_before_recovery(self):
        calibration = optical_calibration
        np = calibration.np
        raw = bytes(range(256)) * 2
        known = {page: raw[page * calibration.CHUNK:(page + 1) * calibration.CHUNK]
                 for page in range(4)}

        for wrong_checksum in (False, True):
            with self.subTest(wrong_checksum=wrong_checksum):
                checksum = zlib.crc32(raw) ^ int(wrong_checksum)
                layout = calibration.TraceLayout(34, checksum, len(raw), len(raw), False, 4)
                actual = calibration.labels(layout, 0, known)
                # Give each symbol a distinct color and vary brightness
                # between the two exposures.
                colors = np.column_stack((24 + 12 * np.arange(16),
                                          60 + 9 * (np.arange(16) ^ 7),
                                          100 + 4 * np.arange(16))).astype(np.uint8)
                samples = np.broadcast_to(colors[actual, :, None, None], (4800, 3, 7, 18))
                screen = calibration.ScreenSamples()
                screen.add(samples - 1)
                screen.add(samples + 1)
                collector = decode_video.Collector()
                for page in (0, 2, 3):
                    data = layout.header(page) + known[page]
                    collector.add_trace(decode.decode(data + zlib.crc32(data).to_bytes(4, "big")))
                recovery = calibration.HueTraceCalibration()
                recovery.windows[layout.identity] = (4.0, 4.2)
                with patch.object(calibration, "sample_trace", return_value={0: screen}):
                    recovered = list(recovery.recover(collector.traces, lambda *_: (), 640, 480, 5))
                if wrong_checksum:
                    self.assertEqual(recovered, [])
                else:
                    self.assertEqual([p["page"] for p in recovered], [1])
                    self.assertEqual(bytes.fromhex(recovered[0]["payload"]), known[1])

    def test_missing_pages_and_distinct_generations(self):
        collector = decode_video.Collector()
        collector.add(decode.decode(packet(pages=2)), 0)
        collector.add(decode.decode(packet(generation=2)), 1)
        first, second = collector.report()
        self.assertFalse(first["complete"])
        self.assertEqual(first["missing_pages"], [1])
        self.assertTrue(second["complete"])
        self.assertTrue(second["consistent"])

    def test_duplicates_and_conflicts(self):
        collector = decode_video.Collector()
        original = decode.decode(packet())
        collector.add(original, 1)
        collector.add(original, 2)
        report = collector.report()[0]
        self.assertEqual(report["pages"][0]["samples"], 2)
        self.assertEqual(report["pages"][0]["last_second"], 2)
        self.assertTrue(report["consistent"])
        collector.add(decode.decode(packet(ids=(2,))), 3)
        report = collector.report()[0]
        self.assertFalse(report["consistent"])
        self.assertEqual(report["pages"][0]["data"], original)

    def test_inconsistent_page_counts_and_repeated_ids(self):
        collector = decode_video.Collector()
        collector.add(decode.decode(packet(pages=2)), 0)
        collector.add(decode.decode(packet(page=1, pages=3)), 1)
        report = collector.report()[0]
        self.assertIn("Advertised page counts disagree", report["issues"])
        self.assertIn("Test IDs repeat across pages", report["issues"])

    def test_summary_disagreement(self):
        collector = decode_video.Collector()
        collector.add(decode.decode(packet()), 0)
        header = decode.SUMMARY_HEADER.pack(b"AS64", 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0)
        data = (header + struct.pack(">I", zlib.crc32(header))).ljust(200, b"\0")
        collector.add(decode.decode(data), 1)
        self.assertIn("Decoded rows disagree with the summary", collector.report()[0]["issues"])

    def test_short_frame_read(self):
        with self.assertRaisesRegex(ValueError, "incomplete frame"):
            decode_video.read_frame(io.BytesIO(b"abc"), 4)
        self.assertIsNone(decode_video.read_frame(io.BytesIO(), 4))

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "requires FFmpeg")
    def test_video_cli(self):
        root = Path(__file__).resolve().parents[1]
        with TemporaryDirectory() as directory:
            source = Path(directory) / "capture.mkv"
            output = Path(directory) / "report.json"
            words = [0, 585, 64, 0, 0, 10, 1, 0, 0, 200] + [0] * 12
            trace = decode.HEADER.pack(b"EE64", 1, len(words), 1, 2, 1)
            trace += struct.pack(">22I", *words)
            trace = (trace + struct.pack(">I", zlib.crc32(trace))).ljust(200, b"\0")
            stacked = frame([packet(pages=2, ids=(585,)), trace])
            images = [bytes(320 * 240), stacked.data, stacked.data]
            subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo",
                            "-pixel_format", "gray", "-video_size", "320x240",
                            "-framerate", "1", "-i", "-", "-c:v", "ffv1", str(source)],
                           input=b"".join(images), check=True, capture_output=True)
            command = [sys.executable, str(root / "tools/decode_video.py"), str(source),
                       "-o", str(output)]
            subprocess.run(command, check=True, capture_output=True)
            report = json.loads(output.read_text())
            self.assertEqual(report["sampled_frames"], 3)
            self.assertEqual(report["valid_frames"], 2)
            self.assertEqual(report["batches"][0]["counts"]["match"], 1)
            self.assertTrue(report["batches"][0]["complete"])
            self.assertEqual(report["batches"][0]["pages"][1]["data"]["trace"]["upper_count"], 200)
            # Incorrect explicit geometry must produce a failing, readable report.
            result = subprocess.run(command + ["--grid", "0", "0", "3", "3"],
                                    capture_output=True)
            self.assertEqual(result.returncode, 1)
            self.assertEqual(json.loads(output.read_text())["batches"], [])

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "requires FFmpeg")
    def test_trace_video_cli(self):
        root = Path(__file__).resolve().parents[1]
        raw = bytes(range(256)) * 3
        chunks = list(trace_packets(raw))
        with TemporaryDirectory() as directory:
            source = Path(directory) / "capture.mkv"
            traces = Path(directory) / "traces"
            results = frame(packet(), 2, 2)
            first = frame(None, 2, 2, extra_grids=list(zip((22, 74, 126, 178), chunks[:4])))
            last = frame(None, 2, 2, extra_grids=[(22, chunks[4])])
            subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo",
                            "-pixel_format", "gray", "-video_size", "640x480",
                            "-framerate", "4", "-i", "-", "-c:v", "ffv1", str(source)],
                           input=results.data + last.data + first.data + last.data + results.data,
                           check=True, capture_output=True)
            command = [sys.executable, str(root / "tools/decode_video.py"), str(source),
                       "--trace-dir", str(traces)]
            for geometry in ([], ["--grid", "20", "44", "6", "6"]):
                with self.subTest(geometry=geometry):
                    result = subprocess.run(command + geometry, check=True, capture_output=True)
                    report = json.loads(result.stdout)
                    trace, = report["traces"]
                    self.assertTrue(trace["complete"])
                    self.assertEqual(Path(trace["file"]).read_bytes(), raw)
                    batch, = report["batches"]
                    self.assertTrue(batch["complete"])
                    self.assertEqual(batch["pages"][0]["samples"], 10)

    def test_trace_rejects_missing_and_conflicting_chunks(self):
        collector = decode_video.Collector()
        first, second = map(decode.decode, trace_packets(bytes(range(256))))
        collector.add(first, 0)
        self.assertEqual(collector.trace_report(None)[0]["missing_pages"], [1])
        collector.add(second, 1)
        self.assertTrue(collector.trace_report(None)[0]["complete"])
        collector.add(dict(second, payload="00" + second["payload"][2:]), 2)
        self.assertFalse(collector.trace_report(None)[0]["complete"])

    def test_text_trace_preserves_partial_diagnostics(self):
        raw = b"ACCU64/1 TRACE 1 1038 0 DIFFERENT 00002A00 00000000 00000000 0\n"
        raw += b"ACCU64/1 TRACETRUNCATED\n"
        collector = decode_video.Collector()
        for chunk in trace_packets(raw, test_id=1038):
            collector.add(decode.decode(chunk), 0)
        with TemporaryDirectory() as directory:
            trace, = collector.trace_report(Path(directory))
            self.assertTrue(trace["truncated"])
            self.assertTrue(trace["complete"])
            output = Path(trace["file"])
            self.assertEqual(output.suffix, ".txt")
            self.assertEqual(output.read_bytes(), raw)


if __name__ == "__main__":
    unittest.main()
