import unittest

from tools.check_rdram_mode_auto import compare_settling, late_predecessor_pairs


def report(dram_code):
    samples = []
    for schedule, code in (("early_read", 25), ("device_type", 25), ("uncached_ram", dram_code)):
        sample = dict(role="read", mode_bit_28=False, code=code)
        samples.append(dict(visit=0, schedule=schedule, samples=[sample, sample]))
    return dict(version=3, tested=1, chips=[dict(address=0xa3f0080c, rows=samples)])


class RdramModeAccessTests(unittest.TestCase):
    def test_alternate_reads_keep_sparse_measured_codes(self):
        refs = [report(25), report(27)]
        for code in (25, 27):
            comparison = compare_settling(report(code), refs)
            self.assertEqual(comparison["readback_issues"], [])
            self.assertEqual(
                comparison["selectors"][0]["hardware_alternate_reads"]["uncached_ram"], [25, 27])
        for code in (26, 31):
            comparison = compare_settling(report(code), refs)
            self.assertEqual(comparison["readback_issues"],
                             [dict(selector=0xa3f0080c, field="response_after_uncached_ram")])

    def test_reciprocal_code_and_aperture_differences_are_signed(self):
        cells = [
            dict(selector=0xa3f0080c, visit=1, predecessor=28,
                 late_codes={"device_type": 26, "uncached_ram": 25},
                 late_apertures={"device_type": [1300, 1350], "uncached_ram": [1300, 1351]}),
            dict(selector=0xa3f0080c, visit=1, predecessor=34,
                 late_codes={"device_type": 25, "uncached_ram": 27},
                 late_apertures={"device_type": [1290, 1340], "uncached_ram": [1302, 1350]}),
        ]
        self.assertEqual(late_predecessor_pairs(cells), [
            dict(selector=0xa3f0080c, visit=1, after_34_minus_after_28={
                 "device_type": dict(code=-1, count=[-60, 40]),
                 "uncached_ram": dict(code=2, count=[-49, 50]),
            }),
        ])


if __name__ == "__main__":
    unittest.main()
