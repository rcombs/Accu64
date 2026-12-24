"""Check independent Cause cuts on both Count halves and their signed contrast."""

import unittest

from tools import check_pi_command_cut as pdc


class PICommandCutTests(unittest.TestCase):
    def test_cause_opening_handles_count_wrap_and_single_clocks(self):
        launch = (0xfffffff8, 0xfffffff9, 0xfffffffc, 0xfffffffd)
        self.assertEqual(pdc.cause_opening((0, 0, 1, 2), launch), 10)
        self.assertEqual(pdc.cause_opening((0, 1, 2, 2), launch), 11)
        self.assertIsNone(pdc.cause_opening((0, 0, 2, 3), launch))

    def test_classification_uses_the_sampled_cause_transition(self):
        rows = []
        for port, transition, extra in (("dry", 4633, 0), ("MI_VERSION", 4633, 0),
                                        ("PI_STATUS", 4636, 3), ("VI_CURRENT", 4638, 0)):
            for cut in range(4632, 4640):
                rows.append(dict(visit=0, flags=0, actual_cut=cut, port=port, read_open_cycles=2337,
                                 read_cycles=25 + extra, extra_read=extra,
                                 cut_cause=pdc.IP2 if cut >= transition else 0))
        found = {r["port"]: r for r in pdc.cuts_by_opening({"rows": rows})}
        self.assertEqual((found["PI_STATUS"]["last_clear"], found["PI_STATUS"]["first_set"]), (4635, 4636))
        self.assertEqual((found["PI_STATUS"]["signed_cause_shift"], found["PI_STATUS"]["classification"]), (3, "both"))
        self.assertEqual((found["VI_CURRENT"]["signed_cause_shift"], found["VI_CURRENT"]["classification"]), (5, "DMA only"))
        self.assertEqual(found["MI_VERSION"]["classification"], "neither")

    def test_compact_ram_cuts_use_their_own_dry_control(self):
        rows = []
        for port, ram, transition in (("dry", False, 4633), ("dry", True, 4635), ("KSEG1 RAM", True, 4638)):
            for cut in (transition - 1, transition):
                rows.append(dict(visit=0, flags=0, actual_cut=cut, port=port, read_open_cycles=2339,
                                 read_cycles=36, extra_read=0, ram_observer=ram,
                                 cut_cause=pdc.IP2 if cut == transition else 0))
        results = {(r["port"], r.get("ram_observer", False)): r for r in pdc.cuts_by_opening({"rows": rows})}
        self.assertEqual(results["dry", False]["first_set"], 4633)
        self.assertEqual(results["dry", True]["first_set"], 4635)
        self.assertEqual(results["KSEG1 RAM", True]["signed_cause_shift"], 3)
