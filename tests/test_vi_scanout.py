import struct
import unittest

from tools.check_vi_output import decode

try:
    import numpy as np
    from PIL import Image
except ImportError:
    np = Image = None

if np is not None:
    from tools.measure_vi_scanout import block_paths, displacement, lags, marker, raster


class ScanoutPackets(unittest.TestCase):
    def packet(self, kind, extra):
        raw = bytearray(2428 + 300 * extra)
        struct.pack_into(
            ">4s15I",
            raw,
            0,
            kind,
            1,
            2704,
            0x900,
            320,
            1,
            32,
            0,
            0,
            0x3003,
            0,
            1,
            5120,
            300,
            0,
            0,
        )
        struct.pack_into(">I", raw, 336, 300)
        return raw

    def test_visit_offsets_and_size(self):
        for kind, stride in [(b"VOP1", 584), (b"VOC1", 544)]:
            raw = self.packet(kind, stride)
            struct.pack_into(">I", raw, 2428 + stride, 194)
            struct.pack_into(">I", raw, len(raw) - 4, 307)
            d = decode(raw)
            self.assertEqual(d["format"], kind.decode())
            self.assertEqual(len(d["visits"]), 300)
            self.assertEqual(d["visits"][1]["delay" if kind == b"VOP1" else "lo"], 194)
            self.assertEqual(d["visits"][-1]["line"][-1], 307)
            with self.assertRaises(ValueError):
                decode(raw[:-4])
            struct.pack_into(">I", raw, 336, 301)
            with self.assertRaises(ValueError):
                decode(raw)

    def test_banks(self):
        raw = self.packet(b"VOB1", 0)
        struct.pack_into(">I", raw, 2424, 312)
        self.assertEqual(decode(raw)["banks"]["restored"][-1], 312)

    def test_uninterrupted_trace(self):
        raw = self.packet(b"VOP1", 584)
        for port in (1, 2):
            struct.pack_into(">I", raw, 352, port)
            struct.pack_into(">2I", raw, 2428 + 72, 24, 0x08430843)
            visits = decode(raw)["visits"]
            self.assertTrue(all("line" not in v for v in visits[:-1]))
            self.assertEqual(len(visits[-1]["line"]), 128)
            self.assertEqual(
                visits[0].get("port_reads"), (24, 0x08430843) if port == 2 else None
            )

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_raster(self):
        raw = self.packet(b"VOR1", 800)
        struct.pack_into(">2I", raw, 344, 3, 40)
        struct.pack_into(">5I", raw, 2428 + 800, 0xFFFFFFF0, 1, 24, 8, 60)
        p = decode(raw)
        self.assertEqual(p["visits"][1][0], (0xFFFFFFF0, 1, 24, 8, 60))
        r = raster(p)
        self.assertEqual(r["max_count"], 17)
        self.assertEqual(r["address"]["00000018"], 1)
        p["operation"] = 0
        self.assertNotIn("data", raster(p))

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_lag(self):
        self.assertEqual(list(lags({"line": [0xE0E0E0FF]}, 896)), [None])
        # First center word, 512+552-8. Blue holds the high nibble
        # relative to the luma base, even when the base ends in 8.
        self.assertEqual(list(lags({"line": [0x5A5960E1]}, 896)), [32])

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_displacement(self):
        trace = np.random.default_rng(4).random(693) * 200
        moved = trace.copy()
        moved[323:] = trace[313:-10]
        result = displacement(trace, moved, 186, 690)
        self.assertEqual(result["shift_samples"], 10)
        self.assertEqual(result["split"], 323)
        self.assertEqual(result["rms_fit"], 0)
        self.assertIsNone(displacement(trace, trace, 186, 690)["split"])

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_marker(self):
        regs = [0] * 14
        regs[9] = 108 << 16
        regs[12] = 896
        p = {
            "programmed": regs,
            "parameter": 0x929,
            "visits": [{"hi": 4, "lo": 1, "open0": 9}] * 300,
        }
        line = np.zeros(693)
        for bit in range(16):
            x = round(-136.5 + 1.1093523 * (108 + (24 + 8 * bit) * 1024 / 896))
            if (0x9200 | 42) >> bit & 1:
                line[x - 2 : x + 3] = 180
        m = marker(line, p)
        self.assertEqual(m["field"], 42)
        self.assertEqual(m["opening"], [5, 8])
        self.assertNotIn("lag_bytes", m)
        p["parameter"] = 0x928
        self.assertNotIn("field", marker(line, p))
        regs[9] = 76 << 16
        self.assertEqual(marker(line, p)["marker"], "clipped")

    @unittest.skipIf(np is None, "Requires NumPy and Pillow")
    def test_stale_cell(self):
        quiet = [0] * 4 + [40, 90, 140, 190]
        # At cell 24 show cell 22. Resume with 24 at cell 25.
        self.assertEqual(
            block_paths(quiet, [40, 140], 2)["by_lag_blocks"],
            {1: {"paths": 1, "possible_positions": [[24]]}},
        )
        self.assertEqual(
            block_paths(quiet, [40, 140], 1), {"first_incompatible_cell": 24}
        )

    @unittest.skipIf(np is None, "Requires NumPy and Pillow")
    def test_hidden_stalls(self):
        paths = block_paths([55] * 9, [55] * 3, 2)["by_lag_blocks"]
        self.assertEqual(paths[0]["paths"], 1)
        self.assertEqual(paths[1], {"paths": 3, "possible_positions": [[24, 25, 26]]})
        self.assertEqual(
            paths[2], {"paths": 3, "possible_positions": [[24, 25], [25, 26]]}
        )
