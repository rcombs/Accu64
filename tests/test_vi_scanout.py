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

    def test_type_probe(self):
        raw = self.packet(b"VOT1", 0) + bytearray(4 + 64 * 1312 + 300 * 24)
        struct.pack_into(">4I", raw, 8, 2707, 0xc09, 320, 237)
        struct.pack_into(">I", raw, 36, 0x3303)
        struct.pack_into(">7I", raw, 344, 0, 234375000, 320, 8, 64, 0x3301, 0)
        struct.pack_into(">320I", raw, 2432 + 32, 0xfffffff0, 8, *range(33, 351))
        struct.pack_into(">I", raw, 86400 - 4, 42)
        struct.pack_into(">6I", raw, -24, 123, 0x3301, 0, 8, 456, 0x3303)
        d = decode(raw)
        self.assertEqual(d["pixel_type"], 3)
        self.assertEqual(d["visits"][0]["slow_intervals"], 1)
        self.assertEqual(d["visits"][-1]["stamps"][-1], 42)
        self.assertEqual(d["bands"][-1]["leave"], 456)
        self.assertEqual(d["bands"][-1]["inner"], d["inner_control"])
        with self.assertRaises(ValueError):
            decode(raw[:-4])
        struct.pack_into(">I", raw, 12, 0xc01)
        struct.pack_into(">I", raw, 36, 0x3301)
        struct.pack_into(">I", raw, 52, 0)
        with self.assertRaises(ValueError):
            decode(raw)
        struct.pack_into(">I", raw, 336, 0)
        self.assertEqual(decode(raw)["bands"], [])
        struct.pack_into(">I", raw, 360, 65)
        with self.assertRaises(ValueError):
            decode(raw)

    def test_stopped_type_has_no_train(self):
        raw = self.packet(b"VOT2", 0) + bytearray(4 + 64 * 1312 + 300 * 24)
        struct.pack_into(">4I", raw, 8, 2707, 0xc00, 320, 237)
        struct.pack_into(">I", raw, 36, 0x3300)
        struct.pack_into(">I", raw, 52, 0)
        struct.pack_into(">I", raw, 336, 0)
        struct.pack_into(">I", raw, 360, 64)
        struct.pack_into(">I", raw, 372, 1)
        struct.pack_into(">I", raw, 2432 + 20, 0x3300)
        d = decode(raw)
        self.assertEqual(d["timing_failures"], 1)
        self.assertNotIn("train", d["visits"][0])
        self.assertEqual(d["bands"], [])

    def test_type_train(self):
        raw = self.packet(b"VOT2", 0) + bytearray(4 + 16 * 1312)
        struct.pack_into(">4I", raw, 8, 2721, 0, 320, 205)
        struct.pack_into(">I", raw, 36, 0x3301)
        struct.pack_into(">I", raw, 52, 0)
        struct.pack_into(">I", raw, 336, 0)
        struct.pack_into(">7I", raw, 344, 0, 10, 0, 8, 16, 0, 0)
        # Delayed intervals at the head and outside the open window
        # do not count. Count wraps between two in-window endpoints.
        anchor = 0xfffff000
        for i, ctrl in [(0, 0x3301), (15, 0x3383)]:
            off = 2432 + 1312 * i
            struct.pack_into(">8I", raw, off, 64, anchor, 2500, 68, 0, ctrl, 0, anchor)
            now = anchor
            for j in range(320):
                now += 25 if j == 0 or (i and j in (179, 216, 300)) else 20
                struct.pack_into(">I", raw, off + 32 + 4 * j, now & 0xffffffff)
        d = decode(raw)
        self.assertEqual(d["sample_mi"], 8)
        self.assertIn("repaint_current", d)
        self.assertEqual(d["visits"][0]["train"], [])
        self.assertEqual(d["visits"][-1]["train"], [3610, 4355])
        self.assertEqual(d["visits"][-1]["mask"], 0x12)
        with self.assertRaises(ValueError):
            decode(raw[:-4])
        struct.pack_into(">I", raw, 360, 17)
        with self.assertRaises(ValueError):
            decode(raw)
        struct.pack_into(">I", raw, 360, 16)
        raw[:4] = b"VOT1"
        with self.assertRaises(ValueError):
            decode(raw)

    def test_irq_packet(self):
        raw = self.packet(b"VOI1", 832)
        struct.pack_into(">4I", raw, 8, 2707, 0xAD5, 320, 99)
        struct.pack_into(">2I", raw, 344, 2392, 24)
        struct.pack_into(">26I", raw, 2428 + 832 + 208, *range(26))
        struct.pack_into(">3I", raw, 2428 + 832 + 312, 256, 0x3383, 456)
        struct.pack_into(">I", raw, -4, 78)
        d = decode(raw)
        v = d["visits"][1]
        self.assertEqual(v["commit"]["offer"], 11)
        self.assertEqual(v["commit"]["rise"], tuple(range(2, 10)))
        self.assertEqual(v["commit"]["post"], tuple(range(13, 21)))
        self.assertEqual(v["commit"]["gate"], 25)
        self.assertEqual((v["stop"], v["control"], v["line"][0]), (256, 0x3383, 456))
        self.assertEqual(d["visits"][-1]["line"][-1], 78)
        with self.assertRaises(ValueError):
            decode(raw[:-4])
        struct.pack_into(">I", raw, 348, 88)
        with self.assertRaises(ValueError):
            decode(raw)

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_irq_bursts_and_counter_wrap(self):
        from tools.measure_vi_scanout import irq_observations, irq_offer, irq_phases, irq_rise

        ack = dict(open=0xFFFFFFFD, close=2, rise=[0, 0] + [1024] * 6,
                   prior=91, offer=92, end=105, post=[1024] * 4 + [0] * 4)
        race = dict(prior=17863, offer=17864, mi=8)
        commit = dict(ack, close=1, rise=[1024] * 8, prior=92)
        self.assertEqual(irq_rise(ack), (3, 4))
        self.assertEqual(irq_rise(commit), (-7, 1))
        self.assertEqual(irq_offer(commit, commit["open"]), 191)
        visit = dict(ack=ack, race=race, commit=commit)
        self.assertEqual(irq_phases(visit, ack["open"]), dict(ack=1, race=1, commit=2))
        q = irq_observations(visit, 4641 / 35750)
        self.assertEqual(q["ack_before_ip2"], [19, 20])
        self.assertEqual(q["ack_to_fall"], [19, 20])
        self.assertEqual(q["commit_after_ip2"], [190, 198])
        self.assertTrue(q["retained"])
        ack["post"] = [0] * 8
        self.assertIsNone(irq_observations(visit, 4641 / 35750)["ack_to_fall"])
        commit["rise"][2] = 0
        with self.assertRaises(ValueError):
            irq_rise(commit)

    def test_unit_scale_and_deadline_packets(self):
        raw = self.packet(b"VOC1", 544)
        struct.pack_into(">2I", raw, 16, 640, 63)
        self.assertEqual(decode(raw)["width"], 640)

        raw = self.packet(b"VOD1", 800)
        struct.pack_into(">2I", raw, 16, 640, 99)
        struct.pack_into(">4I", raw, 344, 2398, 24, 140 << 16 | 748, 0xFFFFFFFF)
        struct.pack_into(">4I", raw, 2428 + 8 + 16 * 16, 100, 114, 234, 140 << 16 | 748)
        struct.pack_into(">3I", raw, 2428 + 280, 256, 0x3383, 456)
        struct.pack_into(">I", raw, -4, 78)
        d = decode(raw)
        self.assertEqual(d["end_step"], -1)
        v = d["visits"][0]
        self.assertEqual(v["stamps"][-1]["offer"], 100)
        self.assertEqual((v["stop"], v["control"], v["line"][0]), (256, 0x3383, 456))
        self.assertEqual(d["visits"][-1]["line"][-1], 78)
        with self.assertRaises(ValueError):
            decode(raw[:-4])
        struct.pack_into(">I", raw, 356, 3)
        with self.assertRaises(ValueError):
            decode(raw)

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_deadline_same_field(self):
        from tools.measure_vi_scanout import picture
        from tools.measure_vi_window import K, P

        # One field tagged 257. The offer counters wrap before the commit.
        packet = dict(format="VOD1", parameter=0xAE1, bpp=32, delay=2398,
                      extended_window=140 << 16 | 748,
                      end_step=1, programmed=[0] * 9 + [140 << 16 | 626, 0, 0, 1024])
        ticks = round(299 * 263 * 3094 * 46875000 / 48681818)
        packet["visits"] = [{"hi": 0} for _ in range(300)]
        packet["visits"][-1]["hi"] = ticks
        packet["visits"][257].update(lo=0xFFFFFFFF - 32430, hi=0xFFFFFFFF - 32400)
        packet["visits"][257]["stamps"] = [
            {"offer": (i * 17875 - 30000) & 0xFFFFFFFF} for i in range(17)
        ]
        im = np.zeros((240, 720))
        for i, end in enumerate(range(626, 642)):
            im[2 + 6 * i, 40:round(K + P * end)] = 150
            im[3 + 6 * i, 40:round(K + P * (748 if end >= 632 else end))] = 150
        for i, digit in enumerate([1, 24, 1, 31 ^ 24]):
            im[94 + i, 40:round(K + P * (430 + 8 * digit))] = 50
        im[98:100, 40:707] = 50
        im[99, 581:604] = 200
        result = picture(im, packet)
        self.assertEqual(result["field"], 257)
        self.assertEqual(result["end_bracket"], [631, 632])
        self.assertEqual(result["corrected_end"], [631, 632])
        self.assertEqual(result["column"], 581)
        lo, hi = result["offer_lead_dots"]
        self.assertAlmostEqual(hi - lo, 30 * 4641 / 17875, places=2)
        self.assertAlmostEqual(hi, result["dot"] - 2401 * 4641 / 17875, places=2)
        self.assertLess(abs(result["reference_offset_dots"]), 0.6)
        damaged = im.copy()
        damaged[3] = 0
        self.assertEqual(picture(damaged, packet)["status"], "unexpected reference")
        damaged[3, 40:707] = 150
        self.assertEqual(picture(damaged, packet)["status"], "nonmonotonic")
        damaged = im.copy()
        damaged[99] = 0
        self.assertEqual(picture(damaged, packet)["status"], "unexpected commit window")
        packet["parameter"] = 0xAF1
        self.assertEqual(picture(im, packet)["status"], "unidentified field")
        packet["parameter"] = 0xAE1
        packet["visits"][257]["stamps"][-1]["offer"] += 3
        adjusted = picture(im, packet)
        self.assertAlmostEqual(adjusted["lead_dots"][0], result["lead_dots"][0] - 0.779, places=2)
        packet["bpp"] = 16
        self.assertEqual(picture(im, packet)["status"], "unidentified field")
        packet["bpp"] = 32
        im[97] = 0
        self.assertEqual(picture(im, packet)["status"], "unidentified field")

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_irq_photo_does_not_accept_a_window_sweep(self):
        from tools.measure_vi_scanout import picture
        from tools.measure_vi_window import K, P

        # The same setting digits occur in VOD1 ae1 and VOI1 ac1.
        packet = dict(format="VOI1", parameter=0xAC1, bpp=16, delay=2392,
                      programmed=[0] * 9 + [140 << 16 | 748, 0, 0, 1024])
        ticks = round(299 * 263 * 3094 * 46875000 / 48681818)
        visits = packet["visits"] = [{} for _ in range(300)]
        edge = dict(open=0, close=4, rise=[0, 0] + [1024] * 6, prior=2400,
                    offer=2400, end=2413, post=[1024] * 4 + [0] * 4)
        visits[0] = dict(ack=edge, race=dict(prior=17865, offer=17866, mi=0), commit=edge)
        visits[-1] = dict(commit=dict(open=ticks))
        im = np.zeros((240, 720))
        im[98:100, 40:707] = 50
        im[99, 577:604] = 200
        for i, digit in enumerate([0, 0, 1, 30]):
            im[94 + i, 40:round(K + P * (430 + 8 * digit))] = 50
        self.assertEqual(picture(im, packet)["status"], "unidentified field")
        im[97, round(K + P * 438):] = 0
        q = picture(im, packet)
        self.assertEqual((q["status"], q["field"], q["column"]), ("ok", 0, 577))
        self.assertEqual(q["commit_after_ip2"], [4798, 4799])
        lo, hi = q["ip2_lead_dots"]
        self.assertAlmostEqual(lo, q["dot"] - 4799 * 4641 / 35750, places=2)
        self.assertAlmostEqual(hi - lo, 4641 / 35750, places=2)

    def test_commit_address(self):
        raw = self.packet(b"VOC1", 544)
        self.assertEqual(decode(raw)["target_address"], 24)
        struct.pack_into(">I", raw, 352, 64)
        self.assertEqual(decode(raw)["target_address"], 88)
        struct.pack_into(">I", raw, 352, 63)
        with self.assertRaises(ValueError):
            decode(raw)

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_interior_split(self):
        from tools.measure_vi_scanout import picture

        packet = dict(format="VOC1", parameter=0xA2B, height=63, delay=1984,
                      programmed=[0] * 9 + [127 << 16, 0, 0, 256])
        im = np.zeros((240, 720))
        im[62:64, 49:177] = im[62:64, 320:461] = im[62:64, 604:692] = 200
        im[63, 488:604] = 200
        result = picture(im, packet)
        self.assertEqual(result["newly_bright"], [[488, 604]])
        self.assertEqual(result["interior_splits"], [
            {"column": 488, "source_x": 102, "dots_after_requested_delay": 35.65}
        ])
        im[63, 49:692] = 200
        result = picture(im, packet)
        self.assertEqual(result["newly_bright"], [[177, 320], [461, 604]])
        self.assertEqual(result["interior_splits"], [])
        # First upper-bank pixel visible at dx=64. No interior split.
        im.fill(0)
        im[63, 156:707] = 200
        packet.update(parameter=0xA70, programmed=[0] * 9 + [140 << 16, 0, 0, 64])
        self.assertEqual(picture(im, packet)["interior_splits"], [])

    @unittest.skipIf(np is None, "Requires Pillow and NumPy")
    def test_upper_bank_offer(self):
        from tools.measure_vi_scanout import timings

        raw = self.packet(b"VOC1", 544)
        struct.pack_into(">I", raw, 336, 2)
        struct.pack_into(">I", raw, 352, 64)
        for i in range(2):
            struct.pack_into(">4I", raw, 2428 + i * 544 + 32 + 4 * 88, 1, 2, 255, 0)
        self.assertEqual(
            timings(decode(raw))["target"],
            {"00000001 00000002 000000ff 00000000": 2},
        )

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
        trace = np.random.default_rng(4).random(720) * 200
        moved = trace.copy()
        moved[323:] = trace[313:-10]
        result = displacement(trace, moved, 199, 700)
        self.assertEqual(result["shift_samples"], 10)
        self.assertEqual(result["split"], 323)
        self.assertEqual(result["rms_fit"], 0)
        self.assertIsNone(displacement(trace, trace, 199, 700)["split"])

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
        line = np.zeros(720)
        for bit in range(16):
            x = round(-123.5 + 1.10935 * (108 + (24 + 8 * bit) * 1024 / 896))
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
