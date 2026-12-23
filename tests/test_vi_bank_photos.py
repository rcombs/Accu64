import unittest
from pathlib import Path

try:
    import numpy
    from PIL import Image
except ImportError:
    numpy = Image = None

if numpy is not None:
    from tools.measure_vi_scanout import banks, read


class BankPhotos(unittest.TestCase):
    @unittest.skipIf(numpy is None, "Requires Pillow and NumPy")
    def test_full_height_bank_photos(self):
        directory = Path(__file__).resolve().parents[1] / "docs/screenshots/vi"
        for name, parameter in [
            ("source", 0x808),
            ("frozen", 0x809),
            ("swapped", 0x80D),
        ]:
            measured = banks(read(directory / f"banks-{name}.png"), parameter)
            model = "memory" if name == "source" else "bank offset 32"
            self.assertEqual(measured["best_model_counts"], {model: 224})
            self.assertEqual(measured["different_threshold_codes"], 0)


@unittest.skipIf(numpy is None, "Requires Pillow and NumPy")
class LivePhotos(unittest.TestCase):
    def photo(self, name):
        directory = Path(__file__).resolve().parents[1] / "docs/screenshots/vi"
        return read(directory / f"{name}.png")

    def test_read_control_and_writes(self):
        from tools.measure_vi_scanout import picture

        idle = self.photo("port-idle")
        p = {"format": "VOR1", "parameter": 0xB23, "height": 63}
        result = picture(self.photo("port-reads"), p, idle)
        self.assertEqual(result["bright_center_rows"], [])
        self.assertLess(result["mean_absolute_difference"], 1)
        for action in ("select", "write"):
            bands = picture(self.photo(f"port-{action}"), p)
            self.assertEqual(bands["bright_center_rows"], [[12, 20], [28, 36]])
        self.assertEqual(
            picture(self.photo("port-commit"), p)["bright_center_rows"], [[55, 56]]
        )

    def test_displaced_line(self):
        from tools.measure_vi_scanout import displacement

        quiet = self.photo("pressure-quiet")[55]
        loaded = self.photo("pressure-loaded")[55]
        fit = displacement(quiet, loaded, 186, 687)
        self.assertEqual(fit["changed_extent"], [323, 686])
        self.assertEqual(fit["split"], 323)
        self.assertEqual(fit["shift_samples"], 10.2)
        self.assertLess(fit["rms_fit"], 2)
