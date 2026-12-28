"""A public cursor milestone is distinct from a complete parcel."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_rdram_three_parcel as parcel


class ParcelTests(unittest.TestCase):
    def test_partial_milestone_and_full_cursor_parcel(self):
        base = dict(flags=0, geometry=3, window=1, swap=0, tagged=1, sp=1, probe=0, read=0,
                    boundary=0x1600, ri_before=0x7e3634,
                    beam=[-6, -2], initial=[3, 5], release=[6, 8], first_end=[52, 55], second_end=[115, 118],
                    old_busy=True, new=False, sample=[50, 56], sp_offer=[38, 56], slots=8, pre_current=0x15e0)
        early = dict(base, observer=parcel.SP_DATA, current=0x15f8)
        late = dict(base, observer=parcel.DPC_CURSOR, current=0x1620, slots=16, sample=[74, 80])
        within = parcel.measure([dict(early, current=0x15e0), dict(late, current=0x15f8)])[0]
        self.assertEqual(within["cursor_movements"][0]["advanced_bytes"], 24)
        self.assertEqual(within["cursor_crossings"], [])
        cut = parcel.measure([early, late])[0]
        self.assertEqual(cut["cursor_crossings"][0]["milestone_crossings"], 1)
        self.assertEqual(cut["full_cursor_parcels"], [])
        full = parcel.measure([early, dict(late, current=0x1688)])[0]
        self.assertEqual(full["full_cursor_parcels"][0]["full_parcels_after_first_boundary"], 1)
        self.assertEqual(full["full_content_parcels"], [])

    def test_single_visit_upper_bound_from_current_around_sp_service(self):
        published = dict(flags=0, geometry=3, window=2, swap=0, tagged=1, sp=1, probe=0, read=0,
                         boundary=0x1600, slots=20, observer=parcel.SP_DATA, old_busy=False, new=True,
                         sample=[80, 90], sp_offer=[60, 90], pre_current=0x15f8, current=0x1620)
        bound = parcel.measure([published])[0]["same_visit_cursor_bounds"][0]
        self.assertEqual(bound["advance_upper_bytes"], 40)
        self.assertEqual(bound["milestone_upper"], 1)
