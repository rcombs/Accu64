"""PGW1 compares return stamps on the same BANK clock, including across Count wrap."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_pi_writer_guard as pgw


def sweep(skew, bank, origin):
    rows = []
    for i, arm in enumerate((pgw.CAUSE, pgw.PARKED, pgw.SHORT, pgw.TAIL)):
        # The tail opens 22 clocks earlier and returns one clock later.
        base = (origin + 64 * i * pgw.BANK_COUNT) & 0xffffffff
        start = 100 if arm == pgw.TAIL else 111
        row = dict(sequence=i, done=True, flags=0, visit=0, bank=bank, skew=skew, tail=128, arm=arm,
                   tap_age=pgw.CAUSE_AGE if arm == pgw.CAUSE else 5968, opening_bank_cpu=[0, 24],
                   normalized_launch_bank=[0, 1], launch_anchor=1, cause_at_open=False, cause_anchor=[0, 1],
                   open0=0, open1=1, tap_lo=base + start, tap_hi=base + 140,
                   close1=base + 141 + (arm == pgw.TAIL), opening_cpu=2 * start,
                   return_cpu=280 + (arm == pgw.TAIL), duration_cpu=280 + (arm == pgw.TAIL) - 2 * start)
        for j, edge in enumerate(pgw.EDGES):
            row[edge + "_lo"] = base + j * pgw.BANK_COUNT
            row[edge + "_hi"] = row[edge + "_lo"] + 1
        rows.append(row)
    return rows


class WriterGuard(unittest.TestCase):
    def test_duration_is_not_the_return_shift(self):
        for skew in (0, 24):
            rows = sweep(skew, 1, 0xffff0000)
            contrast, = pgw.contrasts(dict(profile=pgw.COMPACT, rows=rows))
            self.assertEqual(contrast["tail_minus_short"], 23)
            opened, returned = contrast["opening_shift"], contrast["return_shift"]
            self.assertLess(opened[0], -22)
            self.assertGreater(opened[1], -22)
            self.assertEqual(returned, [x + 23 for x in opened])
            self.assertLess(returned[1], 3)

    def test_full_sweeps_fit_independently(self):
        rows = sweep(0, 0, 1000) + sweep(24, 1, 2000000)
        full = list(pgw.contrasts(dict(profile=15, rows=rows)))
        self.assertEqual(len(full), 2)
        self.assertTrue(all(c["return_shift"] for c in full))
        # No shared epoch. Keep the raw differences for a failed compact packet.
        compact = list(pgw.contrasts(dict(profile=pgw.COMPACT, rows=rows)))
        self.assertEqual([c["return_shift"] for c in compact], [None, None])
        self.assertEqual([c["tail_minus_short"] for c in compact], [23, 23])
