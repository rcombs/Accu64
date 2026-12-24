import csv
import unittest
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError:
    np = Image = None

if np is not None:
    from tools.measure_vi_band import REFERENCE, symbols
    from tools.measure_vi_scanout import picture
    from tools.measure_vi_window import analyze, read

SAMPLES = Path(__file__).resolve().parents[1] / "docs/screenshots/vi"


@unittest.skipIf(np is None, "Native capture analysis requires Pillow and NumPy")
class ViWindowImages(unittest.TestCase):
    def test_tagged_deadlines(self):
        with (SAMPLES / "deadline-fields.csv").open() as f:
            records = {(r["run"], r["file"]): r for r in csv.DictReader(f)}
        for bpp, name in [(16, "case-003-3.png"), (32, "case-004-4.png")]:
            row = records["tag", name]
            field = int(row["field"])
            # Translate the two independent Count differences to a
            # zero origin. No acquisition timestamp enters the packet.
            visits = [{"hi": 0} for _ in range(300)]
            visits[-1]["hi"] = int(row["ticks"])
            visits[field].update(lo=-int(row["bracket"]), stamps=[
                {"offer": 2398 + 17875 * i + int(lag)}
                for i, lag in enumerate(row["lag"].split())
            ])
            packet = dict(format="VOD1", parameter=0xAE1, bpp=bpp, visits=visits,
                          extended_window=140 << 16 | 748, delay=2398, end_step=1,
                          programmed=[0] * 9 + [140 << 16 | 626, 0, 0, 1024])
            frame = read(SAMPLES / f"deadline-{bpp}.png")
            q = picture(frame, packet)
            self.assertEqual(q["status"], "ok")
            self.assertEqual(q["field"], field)
            self.assertEqual(q["end_bracket"], [628, 629])
            self.assertEqual(q["column"], 578)
            for prefix in ("", "offer_"):
                expected = [float(row[prefix + key]) for key in ("lo", "hi")]
                np.testing.assert_allclose(q[prefix + "lead_dots"], expected, atol=0.002)

    def test_primed_and_direct_bars(self):
        primed = symbols(REFERENCE / "primed.png")
        direct = symbols(REFERENCE / "direct.png")
        self.assertEqual(primed.tolist(), np.repeat([4, 2, 1, 6, 3, 5, 7, 0], 8).tolist())
        self.assertEqual(direct.tolist(), [0] * 32 + np.repeat([4, 2, 1, 7, 3, 5, 6, 0], 4).tolist())

    def test_guard_history(self):
        original = symbols(REFERENCE / "original-guards.png")
        changed = symbols(REFERENCE / "changed-guards.png")
        np.testing.assert_array_equal(symbols(SAMPLES / "2703-00.png"), original)
        np.testing.assert_array_equal(original[:32], changed[:32])
        self.assertEqual("".join(map(str, changed[32:])), "41270033665570701111222244447365")

    def test_solid_guards_and_partial_writes(self):
        for color, code in [("green", 2), ("magenta", 5)]:
            actual = symbols(REFERENCE / (color + "-guards.png"))
            self.assertEqual(actual.tolist(), [0] * 32 + [code] * 32)
        up = symbols(REFERENCE / "lanes-ascending.png")
        down = symbols(REFERENCE / "lanes-descending.png")
        self.assertEqual(up[:32].tolist(), [0] * 32)
        self.assertTrue(down[:32].any())
        np.testing.assert_array_equal(up[32:], down[32:])
        self.assertFalse(np.array_equal(up[32:], symbols(REFERENCE / "lanes-full.png")[32:]))

    def test_live_commit_pair(self):
        for arg, start, dx, column, x in [
            (0xA2B, 127, 256, 488, 102),
            (0xA7B, 140, 64, 529, 24),
            (0xA8B, 140, 32, 600, 12),
            (0xAAB, 140, 1024, 477, 397),
        ]:
            packet = dict(format="VOC1", parameter=arg, height=63, delay=1984,
                          programmed=[0] * 9 + [start << 16, 0, 0, dx])
            for bpp in (16, 32):
                frame = read(SAMPLES / f"commit-{bpp}-dx{dx}.png")
                split, = picture(frame, packet)["interior_splits"]
                self.assertEqual((split["column"], split["source_x"]), (column, x))

    def test_gray_endpoints_and_tag(self):
        window = {"start": 200, "end": 600, "dx": 1024, "offset": 0, "tag": 73, "pattern": 0}
        frame = SAMPLES / "window-400.png"
        result = analyze(frame, window)
        self.assertEqual(result["lock"], "ok")
        self.assertEqual((result["xFirst"], result["xLast"]), (3, 395))
        self.assertAlmostEqual(result["width"], 393, delta=0.04)
        self.assertAlmostEqual(result["adj50"], 7, delta=0.04)
        window["tag"] += 1
        self.assertEqual(analyze(frame, window)["lock"], "id")

    def test_single_dot_has_no_visible_tag(self):
        window = {"start": 320, "end": 328, "dx": 1024, "offset": 0, "tag": 0, "pattern": 2}
        result = analyze(SAMPLES / "window-8.png", window)
        self.assertEqual(result["lock"], "needs bracket")
        self.assertEqual(result["predWidth"], 1)
        self.assertAlmostEqual(result["pulse"], 1.147, delta=0.001)

    def test_both_window_edges(self):
        window = {"start": 108, "end": 748, "dx": 1024, "offset": 0, "tag": 224, "pattern": 0}
        frame = SAMPLES / "window-108-748.png"
        full = analyze(frame, window)
        self.assertEqual((full["lock"], full["clipped"]), ("ok", "none"))
        self.assertEqual((full["xFirst"], full["xLast"]), (3, 635))
        self.assertAlmostEqual(full["L"], 4.09, delta=0.02)
        self.assertAlmostEqual(full["R"], 706.32, delta=0.02)
        self.assertAlmostEqual(full["width"], 633, delta=0.02)

    def test_all_columns_carry_gray_codes(self):
        frame = SAMPLES / "window-104-760.png"
        window = {"start": 104, "end": 760, "dx": 1024, "offset": 0, "tag": 42, "pattern": 0}
        result = analyze(frame, window)
        self.assertEqual((result["lock"], result["clipped"]), ("ok", "both"))
        self.assertEqual((result["xLeftBorder"], result["xRightBorder"]), (3, 651))
        self.assertTrue(np.isnan(result["width"]))

        # Each pair of seven-line bands is one bit and its complement.
        bands = read(frame)[69:209].reshape(10, 2, 7, 720)[:, :, 2:5].mean(axis=2)
        gray = (bands[:, 0] > bands[:, 1]).T @ (1 << np.arange(10))
        expected = np.arange(3, 652)
        np.testing.assert_array_equal(gray[np.r_[True, np.diff(gray) != 0]], expected ^ (expected >> 1))
