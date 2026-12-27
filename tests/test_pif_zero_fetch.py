"""Check that PZF1 distinguishes an early CPU close from extra serial periods."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_pif_zero_fetch as pzf


def triplet(cpu_clock):
    count, half = divmod(cpu_clock, 2)
    return count, count + 1 + half, count + 3


def make_row(visit, phase, arm, fetch_shift=0):
    no_fetch = arm >= len(pzf.LENGTHS)
    length = 0 if no_fetch else pzf.LENGTHS[arm]
    control_pc = 0x8020F100
    anchor_close = (1000 + 250 * visit) * pzf.PERIOD
    opening = anchor_close + pzf.BASE_GAP + phase
    if no_fetch:
        closing = opening + (9, 361, 713)[arm - len(pzf.LENGTHS)]
    else:
        earliest = opening + pzf.FETCH_MIN + pzf.FETCH_WORD * length
        # Always allow another whole period. A one-clock mutation
        # still meets the latency floor and exercises the grid check.
        closing = ((earliest + pzf.PERIOD - 1) // pzf.PERIOD + 1) * pzf.PERIOD + fetch_shift
    lead = 640 if length in (8, 24) else 1152
    line_upper = anchor_close // 2 - lead - 1000
    line_lower = line_upper - 24
    quiet = line_lower - 8200
    anchor_open = 2 * (line_upper + lead + 8)
    return pzf.ROWS[2].pack(
        phase, arm, control_pc if no_fetch else pzf.RAM - 4 * length, 0, 0, 0x7E3634, 0x7E3634, 0, 0,
        0, 0, quiet, quiet - 48, quiet - 24,
        *triplet(anchor_open - 6), *triplet(anchor_close), 0,
        *triplet(opening - 6), *triplet(closing), 0x53A9, 0,
        0, 0, closing // 2 + 100, phase % 2, line_lower, line_upper, lead,
    )


def packet(profile, fetch_shift=0):
    header = pzf.HEADER.pack(
        0x505A4631, 2, profile, pzf.COUNT, 0, pzf.ROWS[2].size, 14_000_000,
        0x8020F000, pzf.RAM, 0x8020F100, 0x03E00008, 0x340253A9,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    )
    cells = range(pzf.COUNT) if profile == 3 else reversed(range(pzf.COUNT))
    return header + make_row(0, 0, 0) + b"".join(
        make_row(visit, *divmod(cell, pzf.ARMS), fetch_shift) for visit, cell in enumerate(cells, 1)
    )


class PifZeroFetchTest(unittest.TestCase):
    def test_accepts_extra_whole_periods(self):
        for profile in pzf.PROFILES:
            with self.subTest(profile=profile):
                result = pzf.decode(packet(profile), check=True)
                fetches = [r for r in result["rows"] if r["length"] is not None]
                self.assertEqual(len(fetches), 768)
                self.assertTrue(all(r["excess_return_cpu"] == pzf.PERIOD for r in fetches))

    def test_rejects_every_fetch_one_clock_early(self):
        for profile in pzf.PROFILES:
            with self.subTest(profile=profile):
                mutant = packet(profile, fetch_shift=-1)
                fetches = [r for r in pzf.decode(mutant)["rows"] if r["length"] is not None]
                self.assertTrue(all(r["closing_phase"] == 95 and r["excess_return_cpu"] == 95 for r in fetches))
                for row in fetches:
                    pzf.check_line(row)
                with self.assertRaisesRegex(ValueError, "off-grid or early fetch"):
                    pzf.decode(mutant, check=True)


if __name__ == "__main__":
    unittest.main()
