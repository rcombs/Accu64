import unittest
from pathlib import Path
from unittest.mock import patch

try:
    import numpy as np
    from PIL import Image
except ImportError:
    np = Image = None

if np is not None:
    from tools.measure_vi_band import REFERENCE, symbols
    from tools.measure_vi_window import analyze, read

SAMPLES = Path(__file__).resolve().parents[1] / "docs/screenshots/vi"


@unittest.skipIf(np is None, "Native capture analysis requires Pillow and NumPy")
class ViWindowImages(unittest.TestCase):
    def test_primed_and_direct_bars(self):
        primed = symbols(REFERENCE / "primed.png")
        direct = symbols(REFERENCE / "direct.png")
        self.assertEqual(primed.tolist(), np.repeat([4, 2, 1, 6, 3, 5, 7, 0], 8).tolist())
        self.assertEqual(direct.tolist(), [0] * 32 + np.repeat([4, 2, 1, 7, 3, 5, 6, 0], 4).tolist())

    def test_guard_colors_with_rec601_capture(self):
        reference = symbols(REFERENCE / "original-guards.png")
        frame = REFERENCE / "original-guards-601.png"
        changed = np.flatnonzero(symbols(frame) != reference) + 64
        self.assertEqual(changed.tolist(), [101, 103, 119, 121])
        np.testing.assert_array_equal(symbols(frame, rec601=True), reference)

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
        self.assertAlmostEqual(result["pulse"], 1.134, delta=0.001)

    def test_full_window_and_original_crop(self):
        window = {"start": 108, "end": 748, "dx": 1024, "offset": 0, "tag": 224, "pattern": 0}
        frame = SAMPLES / "window-108-748.png"
        full = analyze(frame, window)
        self.assertEqual((full["lock"], full["clipped"]), ("ok", "none"))
        self.assertEqual((full["xFirst"], full["xLast"]), (3, 635))
        self.assertAlmostEqual(full["L"], 4.09, delta=0.02)
        self.assertAlmostEqual(full["R"], 706.32, delta=0.02)
        self.assertAlmostEqual(full["width"], 633, delta=0.02)

        # The old source filter hid both crossings but preserved the chart.
        with patch("tools.measure_vi_window.read", return_value=read(frame)[8:232, 13:706]):
            crop = analyze(frame, window)
        self.assertEqual((crop["lock"], crop["clipped"]), ("ok", "both"))
        self.assertTrue(np.isnan(crop["L"]) and np.isnan(crop["R"]))
        self.assertNotIn("xFirst", crop)
        self.assertNotIn("xLast", crop)
        self.assertEqual((crop["xLeftBorder"], crop["xRightBorder"]), (11, 635))
        self.assertAlmostEqual(full["a"] - crop["a"], 13, delta=0.01)
        self.assertAlmostEqual(full["b"], crop["b"], delta=0.00001)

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
