import unittest
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError:
    np = Image = None

if np is not None:
    from tools.measure_vi_band import REFERENCE, symbols
    from tools.measure_vi_window import analyze

SAMPLES = Path(__file__).resolve().parents[1] / "docs/screenshots/vi"


@unittest.skipIf(np is None, "Native capture analysis requires Pillow and NumPy")
class ViWindowImages(unittest.TestCase):
    def test_primed_and_direct_bars(self):
        primed = symbols(REFERENCE / "primed.png")
        direct = symbols(REFERENCE / "direct.png")
        self.assertEqual(primed.tolist(), np.repeat([4, 2, 1, 6, 3, 5, 7, 0], 8).tolist())
        self.assertEqual(direct.tolist(), [0] * 32 + np.repeat([4, 2, 1, 7, 3, 5, 6, 0], 4).tolist())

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
