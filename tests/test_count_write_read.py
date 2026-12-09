import unittest

from tools.check_count_write_read import aperture, launch_phase


class CountWriteReadTests(unittest.TestCase):
    def test_wrapping_aperture_preserves_elapsed_clocks_and_halves(self):
        target = aperture((0xfffffff3, 0xfffffff5, 6, 7, 0x13572468, 0))
        self.assertTrue(target["rollover"])
        self.assertEqual((target["opening_half"], target["closing_half"], target["cycles"]), (1, 1, 34))

    def test_prewrite_phase_uses_actual_elapsed_slots(self):
        first = aperture((99, 102, 119, 120, 0x13572468, 0))
        second = aperture((199, 202, 220, 220, 0x13572468, 0))
        self.assertEqual(launch_phase(first, second, 300, 1), 1)
        # Moving both labels by two Counts moves their label residues.
        # The physical phase at the pre-write mark is unchanged.
        shifted_first = aperture((101, 104, 121, 122, 0x13572468, 0))
        shifted_second = aperture((201, 204, 222, 222, 0x13572468, 0))
        self.assertEqual(launch_phase(shifted_first, shifted_second, 302, 1), 1)

    def test_two_long_returns_at_same_phase_are_ambiguous(self):
        first = aperture((99, 102, 120, 120, 0x13572468, 0))
        second = aperture((198, 201, 219, 219, 0x13572468, 0))
        self.assertIsNone(launch_phase(first, second, 300, 0))
