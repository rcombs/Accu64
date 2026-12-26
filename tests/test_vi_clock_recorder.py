"""Clock recorder capacity, rollover, thermal fits and lossless exports."""

import math
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import check_vi_clock_recorder as recorder, decode, decode_video, scope_mailbox

COUNT = 46875000
STEP = COUNT // 2
VI = 48681818
START = (2 << 32) - STEP // 4
NOMINAL = 7 * 263 * 3094 * COUNT / VI
GEOMETRY = [0x13016, 0x340000, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            0, 0x002501ff, 0x000e0204, 512, 1024]


def make_packet(count, rate, *, stop=1, gap=None):
    duration = count * STEP
    flags = 4 if gap is not None else 0
    rows = []
    for i in range(count):
        slot = i * STEP
        if i == gap:
            rows.append((slot & 0xffffffff, 0, 0, 1 << 18))
            continue
        point = slot + 100
        center = round(NOMINAL * (1 + rate(point / COUNT) / 1e9))
        rows.append((point & 0xffffffff, center - 1, center + 1, 8))
    header = (
        0x56445231, 1, 4000, flags, count, int(gap is not None), stop, (count + 1) // 2,
        1, VI, COUNT, 263, 3094, 7, STEP, 1,
        START >> 32, START & 0xffffffff, duration >> 32, duration & 0xffffffff,
        0x1234, 0x5678, 0, ((START + duration) >> 32) - (START >> 32),
        *GEOMETRY, *GEOMETRY, *GEOMETRY, *([0] * 11),
    )
    return recorder.HEADER.pack(*header) + b"".join(recorder.ROW.pack(*row) for row in rows)


class RecorderTest(unittest.TestCase):
    def test_two_hours_and_repeated_wrap(self):
        raw = make_packet(14400, lambda t: -150)
        self.assertLess(len(raw), 0x40000)
        packet, samples = recorder.decode(raw)
        self.assertEqual(packet["duration_seconds"], 7200)
        self.assertGreater(packet["wraps"], 70)
        self.assertEqual(len(samples), 14400)
        self.assertEqual(samples[-1]["ticks"] - samples[0]["ticks"], 14399 * STEP)
        self.assertTrue(any(b["opening_count"] < a["opening_count"] for a, b in zip(samples, samples[1:])))
        fit = recorder.fit_series(samples)
        self.assertEqual(fit["selected"]["order"], 0)
        self.assertIn("flat within window resolution", fit["limitations"])

    def test_both_drift_signs_and_reversal(self):
        for sign in (-1, 1):
            with self.subTest(sign=sign):
                def rate(t):
                    return 700 + sign * (-7200 * math.expm1(-t / 32) + 4500 * math.expm1(-t / 384))
                _, samples = recorder.decode(make_packet(2400, rate))
                fit = recorder.fit_series(samples)
                selected = fit["selected"]
                self.assertEqual(selected["order"], 2)
                self.assertGreater(sign * selected["amplitude_ppb"][0], 0)
                self.assertLess(sign * selected["amplitude_ppb"][1], 0)
                self.assertEqual(selected["tau_seconds"], [32, 384])

    def test_partial_and_explicit_gap(self):
        raw = make_packet(9, lambda t: t, stop=3, gap=5)
        packet, samples = recorder.decode(raw)
        self.assertEqual(packet["stop"], "USB STOP")
        self.assertEqual(packet["gaps"], 1)
        self.assertEqual(samples[5]["gap"], "missed window")
        self.assertAlmostEqual(samples[6]["seconds"] - samples[4]["seconds"], 1)
        self.assertIn("short capture", recorder.fit_series(samples)["limitations"])
        with self.assertRaises(ValueError):
            recorder.decode(raw[:-1])

    def test_baseline_witnesses_enclose_a_known_rate(self):
        rate = 7300
        raw = bytearray(make_packet(40, lambda t: rate))
        period = NOMINAL / 7 * (1 + rate / 1e9)
        for i in range(40):
            offset = recorder.HEADER.size + i * recorder.ROW.size
            _, low, high, tag = recorder.ROW.unpack_from(raw, offset)
            opening = round(math.ceil(i * STEP / period) * period)
            recorder.ROW.pack_into(raw, offset, opening, low, high, tag)
        p, samples = recorder.decode(bytes(raw))
        baselines = recorder.baseline_samples(p, samples)
        self.assertEqual(len(baselines), 4)
        for span in baselines:
            self.assertIsNone(span["gap"])
            self.assertLess(span["low_ppb"], rate)
            self.assertGreater(span["high_ppb"], rate)
            self.assertLess(span["high_ppb"] - span["low_ppb"], 100)

    def test_mailbox_raw_text_and_optical_chunks(self):
        raw = make_packet(14400, lambda t: 0)
        mailbox = scope_mailbox.HEADER.pack(
            b"ASMB", 1, 0, 4000, 0, len(raw), zlib.crc32(raw), 0x56445231, 4,
            0, 0, 0, 0x260000, 0, 0, 0) + raw
        crc = zlib.crc32(mailbox)
        text = bytearray(f"ACCU64/1 RAW_BEGIN 4000 {len(mailbox)} {crc:08x}\n".encode())
        for offset in range(0, len(mailbox), 96):
            text += f"ACCU64/1 RAW_DATA {offset} {mailbox[offset:offset + 96].hex()}\n".encode()
        text += f"ACCU64/1 RAW_END 4000 {len(mailbox)} {crc:08x}\n".encode()
        self.assertEqual(recorder.summary(bytes(text))["sha256"], recorder.summary(raw)["sha256"])
        size = decode.TRACE_CHUNK_V4
        parts = [mailbox[i:i + size] for i in range(0, len(mailbox), size)]
        collector = decode_video.Collector()
        for i, part in reversed(list(enumerate(parts))):
            frame = decode.TRACE_HEADER_V4.pack(
                b"AT64", 4, 0, len(part), i, len(parts), 4000, len(mailbox), len(mailbox), crc) + part
            collector.add(decode.decode(frame + zlib.crc32(frame).to_bytes(4, "big")), i / 10)
        with TemporaryDirectory() as directory:
            [receipt] = collector.trace_report(Path(directory))
            self.assertTrue(receipt["complete"])
            self.assertEqual(Path(receipt["file"]).read_bytes(), mailbox)
            self.assertEqual(receipt["clock_recorder"]["sha256"], recorder.summary(raw)["sha256"])


if __name__ == "__main__":
    unittest.main()
