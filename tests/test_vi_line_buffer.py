from functools import lru_cache
import hashlib
import random
import struct
import unittest

from tools.vi_line_buffer import NTSC_COUNT_PER_LINE, clock_interval, cpu_group, fully_covered, predict


def scan(mode=3, bpp=2, start=108, span=640, pitch=160, dx=256, dy=0,
         x=0, y=0, v0=37, v1=511, **kwargs):
    registers = dict(ctrl=0x3000 | mode << 8 | (2 if bpp == 2 else 3),
                     origin=0x10000, width=pitch, h_video=start << 16 | (start + span),
                     v_video=v0 << 16 | v1, x_scale=x << 16 | dx, y_scale=y << 16 | dy)
    return predict(registers, **kwargs)


def quarters(result):
    # Same units as the 2708–2710 table in docs/vi-replicate.md.
    return [None if a is None else (a - 0x10000) // 4 for a in result["sources"][::8]]


class ViLineBuffer(unittest.TestCase):
    def test_replicate_edges(self):
        for bpp, edge, expected in ((2, 128, [32, 48, 64, 80]),
                                    (4, 64, [160, 176, 128, 144])):
            before = scan(bpp=bpp, start=edge-1, span=608)
            self.assertEqual(quarters(before), [None, None, 0, 16])
            self.assertEqual(quarters(scan(bpp=bpp, start=edge, span=608)), expected)
        self.assertEqual(quarters(scan(dx=512)), [None, None, 0, 16])
        self.assertEqual(quarters(scan(dx=513)), [160, 176, 128, 144])

    def test_window_and_phase(self):
        self.assertEqual(quarters(scan(start=128, span=125)), [None, None, 0, 16])
        self.assertEqual(quarters(scan(start=128, span=126)), [32, 48, 0, 16])
        self.assertEqual(quarters(scan(start=128, span=380)), [32, 48, 0, 16])
        self.assertEqual(quarters(scan(start=128, span=380, x=512)), [32, 48, 64, 80])

    def test_skipped_trigger(self):
        for dx, expected in ((2048, (39, 38)), (2049, (39, 38)),
                             (2064, (38, 37)), (2128, (39, 40))):
            result = scan(bpp=4, dx=dx, v1=39)
            self.assertEqual(tuple((a - 0x10000) // 128 for a in result["sources"][::16]),
                             expected)
        events = scan(bpp=4, dx=2064, v1=39, schedule_line=0)["schedule"]
        self.assertEqual([e["k"] for e in events if e["base"] is None], [9])
        self.assertEqual(events[9]["dot"], 108 + 128)
        self.assertEqual(events[9]["unique_bytes"], 0)
        self.assertEqual(events[8]["bank"], events[10]["bank"])
        self.assertEqual(events[10]["base"], events[8]["base"] + 128)
        self.assertAlmostEqual(events[10]["gap_rcp"][0], 31 * 4 * 62.5 / 48.681818)

    def test_last_neighbor_window(self):
        for span in range(640, 644):
            events = scan(0, 4, span=span, pitch=320, dx=672, y=512, v0=161, v1=163,
                          schedule_line=0)["schedule"]
            last = events[-1]
            self.assertEqual((last["k"], last["bank"], last["dot"]), (53, 0, 742))
            self.assertEqual(last["dots_to_end"], span - 634)

    def test_fetch_budget(self):
        footprints = ((3, True, 128, 128), (2, True, 64, 128), (1, True, 48, 96),
                      (1, False, 112, 160), (0, True, 96, 128))
        for mode, full, integral, fractional in footprints:
            for line, size in enumerate((integral, fractional)):
                events = scan(mode, 4, v1=41, dy=512, dx=512, schedule_line=line,
                              coverage=lambda a, b: full)["schedule"]
                self.assertEqual({e["unique_bytes"] for e in events}, {size})
        events = scan(bpp=4, v1=39, dx=0, schedule_line=0, count_per_line=3094,
                      ppm=200)["schedule"]
        self.assertEqual([e["dot"] for e in events], [0, 108])
        self.assertEqual(events[1]["count"], clock_interval(1, 432, 200))
        self.assertAlmostEqual(events[1]["gap_rcp"][0], 576 * 0.9998)
        self.assertAlmostEqual(events[1]["gap_rcp"][1], 576 * 1.0002)
        self.assertEqual(len(scan(start=127, schedule_line=0)["schedule"]), 1)
        for options in (dict(schedule_line=-1), dict(schedule_line=1),
                        dict(count_per_line=0), dict(ppm=-1), dict(ppm=float("nan"))):
            with self.assertRaises(ValueError):
                scan(v1=39, **options)

    def test_quiet_wait(self):
        # CURRENT 64 is line 32. Allow a full line of uncertainty at
        # each end of the register-only interval, including poll delay.
        lo, hi = clock_interval(1, NTSC_COUNT_PER_LINE, 500)
        self.assertGreater(32 + (2**18 - 1) / hi, 100)
        self.assertLess(34 + (2**18 + 1) / lo, 150)

    def test_scored_scanouts(self):
        # Independently rebuild the hardware stream for 2711–2719.
        # Each row starts with a fresh seed, then carries all 128 slots.
        def case(mode, bpp, span, dx, *, h=160, x=0, y=0, dy=0, lines=1, partial=None):
            return dict(mode=mode, bpp=bpp, span=span, dx=dx, start=h, x=x, y=y, dy=dy,
                        pitch=256 if mode < 2 else 160, v0=161, v1=161+2*lines), partial

        rows = [
            [case(3, 2, 512, dx, h=h) for h, dx in ((96, 512), (96, 513), (128, 512))],
            [case(3, 2, span, 256, x=x) for span, x in ((380, 0), (380, 512), (382, 0))],
            [case(3, 4, 64, 1024), case(3, 4, 60, 2176), case(3, 4, 61, 2176)],
            [case(3, 4, 314, 256, x=x) for x in (0, 2048, 3072)],
            [case(2, 2, 384, 256, y=y) for y in (0, 1, 1024)],
            [case(2, 4, 320, 256, dy=3584, lines=n) for n in (3, 5, 7)],
            [case(0, 2, 64, 192), case(0, 2, 64, 192, y=512), case(0, 4, 48, 192)],
            [case(1, 2, 64, 192, partial=p) for p in (None, 16, 2)],
            [case(1, 4, 48, 192, y=512, partial=p) for p in (None, 272, 2)],
        ]
        digest = hashlib.sha256()
        for row in rows:
            slots = []
            for i in range(0, 128, 4):
                slots.extend((0xa5005a00 + i*65537, 0xa5005a00 + (i+1)*65537, 64 + i//4, 0))
            for arm, (settings, partial) in enumerate(row):
                def word(i):
                    self.assertIn(i, range(5120))
                    if settings["mode"] != 1:
                        return 0x40010001 | arm << 28 | i << 1
                    value = 0x400100e1 | arm << 28 | (i & 255) << 8 | (i >> 8) << 17
                    return value & ~0xe1 if i-512 == partial else value

                def read(address):
                    i = 512 + (address - 0x10000) // 4
                    return cpu_group(word(i), word(i + 1))

                for line in range((settings["v1"] - 161) // 2):
                    result = scan(**settings, read=read, previous=slots, schedule_line=line, ppm=500)
                    events = [e for e in result["schedule"] if e["base"] is not None]
                    for event in events[1:]:
                        self.assertGreaterEqual(event["gap_rcp"][0], 159)
                    self.assertGreaterEqual(events[-1]["dots_to_end"], 30)
                    if len(events) > 1:
                        self.assertGreaterEqual(events[1]["gap_rcp"][0], 492)
                slots = result["slots"]
                digest.update(struct.pack(">128I", *slots))
        self.assertEqual(digest.hexdigest(),
                         "e7a893dc4915f3304ad8a5e0a28b9da3a2b9722a86cb088697947ab32368e0f4")

    def test_fast_replicate_holdout(self):
        # Mode 3 subset of the separate high-step sweep, in capture order.
        def word(i):
            return 0x400100ff | ((i & 0x7f00) << 9) | ((i & 255) << 8)

        def read(address):
            i = (address - 0x10000 + 4096) // 4
            return cpu_group(word(i), word(i + 1))

        rng = random.Random(426)
        digest = hashlib.sha256()
        for _ in range(60):
            span, x = rng.randrange(60, 641), rng.randrange(4096)
            for bpp in (4, 2):
                dx = rng.randrange(2049 if bpp == 4 else 3500, 4096)
                result = scan(bpp=bpp, span=span, x=x, dx=dx, pitch=512,
                              v0=161, v1=163, read=read)
                digest.update(struct.pack(">128I", *result["slots"]))
        self.assertEqual(digest.hexdigest(),
                         "c222ac2b5b8df7b536ce9bb0fa6592edc837a89ad3c4a53a7a3f2da6e046db1d")

    def test_chart_menu_history(self):
        def source(tag):
            return lambda address: (tag, address, 255, 0)

        chart = scan(2, dy=256, read=source(1))
        self.assertEqual(quarters(chart), [4800, 4800, 4784, 4784])
        menu = scan(2, pitch=320, dx=512, read=source(2), previous=chart["slots"])
        self.assertEqual(quarters(menu), [144, None, 160, None])
        band = scan(read=source(3), previous=menu["slots"])
        self.assertEqual(band["slots"][::4], [2]*8 + [1]*8 + [3]*16)
        self.assertEqual(band["slots"][32:64], chart["slots"][32:64])

    def test_fraction_and_vertical_carry(self):
        self.assertEqual(scan(v0=36, v1=45)["lines"], 4)
        self.assertEqual(scan(v0=37, v1=46)["lines"], 5)
        self.assertEqual(quarters(scan(2, dy=512, v1=43)), [160, 160, 144, 144])
        self.assertEqual(quarters(scan(2, y=1024)), [80, None, 64, None])
        self.assertEqual(quarters(scan(2, y=1)), [80, 160, 64, 144])
        self.assertEqual(quarters(scan(dy=3584, v1=43)), [None, None, 240, 256])

    def test_conditional_aa_halo(self):
        # A partial word immediately before the upper bank's last block.
        full = scan(1, span=128, v1=39, coverage=lambda a, b: True)
        sparse = scan(1, span=128, v1=39, coverage=lambda a, b: a != 0x10000+56)
        self.assertIsNone(full["sources"][16+5])
        self.assertEqual(sparse["sources"][16+5], 0x10000+64-320+8)
        self.assertEqual(full["sources"][31], 0x10000+56)
        self.assertEqual(sparse["sources"][31], 0x10000+56)
        self.assertEqual(sparse["sources"][16+8], 0x10000+64+320)
        with self.assertRaises(ValueError):
            scan(1)

    def test_coverage_and_limits(self):
        self.assertEqual(cpu_group(0x40000890, 0x40010892)[2], 0x0c)
        self.assertFalse(fully_covered((0x10001, 0x10001, 0xfe, 0), 2))
        self.assertTrue(fully_covered((0xe0, 0xfe, 0, 0), 4))
        self.assertFalse(scan()["warnings"])
        self.assertTrue(scan(pitch=159)["warnings"])
        self.assertTrue(scan(0, 4, dx=1024)["warnings"])
        self.assertEqual(scan(v1=37)["sources"], [None]*32)

    def test_unaligned_estimate(self):
        regs = dict(ctrl=0x3302, origin=0x10002, width=320, h_video=128 << 16 | 768,
                    v_video=37 << 16 | 45, x_scale=256, y_scale=0)
        result = predict(regs)
        self.assertTrue(result["warnings"])
        self.assertEqual(quarters(result), [64, 80, 96, 112])
        regs["x_scale"] |= 3072 << 16
        self.assertEqual(quarters(predict(regs)), [98, 114, 66, 82])

    def test_original_console_holdout(self):
        # SHA-256 of the actual 432 x 128 big-endian port reads from the
        # separate NTSC holdout, in capture order. See docs/vi-line-buffer.md.
        def word(i):
            nibble = 15 if i & 64 else ((i >> 1) ^ (i >> 5)) & 15
            pair = nibble if i & 1 else nibble >> 2
            return (0x40000000 | ((i & 0x7f00) << 9) | ((i & 255) << 8) |
                    ((pair & 2) << 15) | (224 if i & 64 else 0) | (pair & 1))

        @lru_cache(None)
        def read(address):
            self.assertTrue(0 <= address < 131072 and address % 8 == 0)
            i = address // 4
            return cpu_group(word(i), word(i + 1))

        seed = []
        for i in range(0, 128, 4):
            seed.extend((0xa5005a00 + i*65537, 0xa5005a00 + (i+1)*65537, 64 + i//4, 0))

        rng = random.Random(0xabc37183)
        digest = hashlib.sha256()
        for j in range(432):
            mode, bpp = j % 4, (2 if j % 8 < 4 else 4)
            h = rng.randrange(48, 194)
            span = rng.randrange(32, 769 - h)
            limit = (2048, 1280, 4096, 4096)[mode] // bpp
            dx = rng.choice([rng.randint(192, limit), rng.randint(192, limit), limit, 192, 256])
            pitch = rng.randrange(4, 161) * 8 // bpp
            dy = rng.randrange(4096)
            max_lines = int(112000 / (pitch * bpp * max(1, dy / 1024))) - 8
            lines = rng.randrange(1, 1 + min(219, max_lines))
            x, y = rng.randrange(4096), rng.randrange(4096)
            origin = 4096 + rng.randrange(0, 256, 8)
            v = rng.randrange(32, 66)
            flags = rng.choice([0, 8, 12, 16, 65536, 65564])
            end = v + 2*lines + rng.randrange(-1, 2)
            regs = dict(ctrl=0x3000 | mode << 8 | (2 if bpp == 2 else 3) | flags,
                        origin=origin, width=pitch, h_video=h << 16 | (h + span),
                        v_video=v << 16 | end, x_scale=x << 16 | dx, y_scale=y << 16 | dy)
            result = predict(regs, read=read, previous=seed)
            self.assertEqual(result["warnings"], [], j)
            digest.update(struct.pack(">128I", *result["slots"]))
        self.assertEqual(digest.hexdigest(),
                         "f43bc8d7bbe4e9784f2462f6abdbf1734fe9bd79f570c79ab123620b7ffed760")
