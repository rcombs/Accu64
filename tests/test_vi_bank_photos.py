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

    def test_long_pressure_sequence(self):
        from tools.measure_vi_scanout import pressure_blocks

        quiet = self.photo("pressure-long-quiet")[55]
        loaded = self.photo("pressure-long-loaded")[55]
        result = pressure_blocks(quiet, loaded, 108)
        self.assertEqual(result["repeat_previous"]["first_incompatible_cell"], 34)
        paths = result["two_back"]["by_lag_blocks"]
        self.assertEqual(set(paths), {7, 8})
        self.assertEqual(paths[8]["paths"], 6)
        self.assertEqual(
            paths[8]["possible_positions"],
            [[34], [42, 43, 44], [47], [52], [56], [59, 60], [64], [68]],
        )

    def test_live_split(self):
        from tools.measure_vi_scanout import intervals

        for delay, threshold in ((1536, 342), (1984, 475)):
            im = self.photo(f"port-split-{delay}")
            self.assertFalse((im[:55, 310:588] > 100).any())
            self.assertEqual(intervals(im[55, 310:588] > 100, 310), [[threshold, 588]])
