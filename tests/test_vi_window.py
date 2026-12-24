import csv
import unittest
from collections import Counter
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
    def test_type_one_band(self):
        for profile in ("c09", "c0a", "c0b", "c0c"):
            with self.subTest(profile=profile):
                with Image.open(SAMPLES / f"type-{profile}.png") as image:
                    self.assertEqual(image.size, (720, 240))
                    rows = np.asarray(image.convert("RGB"))[:, 90:650].mean(axis=(1, 2))
                edges = np.flatnonzero(np.diff(rows > 10)) + 1
                expected = [1, 238] if profile == "c0b" else [1, 62, 142, 238]
                self.assertEqual(edges.tolist(), expected)

    def test_irq_deadlines(self):
        from tools.measure_vi_scanout import deadline_tag, irq_offer, irq_rise
        from tools.measure_vi_window import K, P, cross

        with (SAMPLES / "irq-holds.csv").open() as f:
            holds = {(r["run"], r["generation"]): r for r in csv.DictReader(f)}
        self.assertEqual({(int(h["test"]), int(h["arg"], 16)) for h in holds.values()},
                         {(t, a) for t in (2703, 2707) for a in range(0xac0, 0xae0)})
        totals = Counter()
        with (SAMPLES / "irq-edges.csv").open() as f:
            for row in csv.DictReader(f):
                key = row["run"], row["generation"]
                for outcome in ("cleared", "retained"):
                    totals[key, outcome] += int(row[outcome])
                self.assertLessEqual(float(row["clear_lower"]), float(row["retained_upper"]))
        seen = set()
        found = []
        with (SAMPLES / "irq-fields.csv").open() as f:
            for row in csv.DictReader(f):
                key = row["run"], row["generation"]
                hold = holds[key]
                self.assertNotIn((key, row["field"]), seen)
                seen.add((key, row["field"]))
                totals[key, "images"] += 1
                for name in ("test", "arg", "dx"):
                    self.assertEqual(row[name], hold[name])
                stamp = {k: int(row[k]) for k in ("open", "close", "prior", "offer")}
                stamp["rise"] = [int(v) << 10 for v in row["rise"]]
                phase = irq_offer(stamp, int(hold["origin"])) - int(hold["fast_phase"])
                self.assertEqual(phase % 3, int(row["phase"]))
                age = irq_offer(stamp, stamp["open"])
                lo, hi = irq_rise(stamp)
                self.assertEqual((age - hi, age - lo), (int(row["age_lo"]), int(row["age_hi"])))
                rate = 299 * 263 * 3094 / (8 * int(hold["ticks"]))
                dot = float(row["dot"])
                self.assertAlmostEqual(dot - (age - lo) * rate, float(row["lo"]), delta=0.0011)
                self.assertAlmostEqual(dot - (age - hi) * rate, float(row["hi"]), delta=0.0011)
                if row["run"] != "matrix" or row["file"] not in ("case-004-5.png", "case-014-2.png"):
                    continue
                bpp = 16 if row["test"] == "2703" else 32
                frame = read(SAMPLES / f"irq-{bpp}.png")
                packet = dict(format="VOI1", parameter=int(row["arg"], 16), bpp=bpp,
                              visits=range(300))
                self.assertEqual(deadline_tag(frame, packet), int(row["field"]))
                c = int(row["column"])
                mid = (frame[98, c-3:c].mean() + frame[99, c+2:c+5].mean()) / 2
                self.assertAlmostEqual((cross(frame[99] - mid, c, 1) - K) / P, dot, places=3)
                found.append(bpp)
        self.assertCountEqual(found, [16, 32])
        for key, hold in holds.items():
            self.assertEqual(totals[key, "cleared"] + totals[key, "retained"], 300)
            for name in ("cleared", "retained", "images"):
                self.assertEqual(totals[key, name], int(hold[name]))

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
