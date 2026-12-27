"""Check absolute Count half phases and recovered issue scheduling in SBP1."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_si_boot_phase as sbp


class SIBootPhaseTests(unittest.TestCase):
    def packet(self, gate=10464):
        header = [0] * 34
        header[:8] = [0x53425031, 1, 0, 2, sbp.READS, sbp.ROW.size, 0x8020f000, 0x8020f080]
        header[28:] = [0x41434331, 17, 500, 1, 700, 803]
        first = sbp.ROW.pack(0, 0, 0, 0, 1200, 1201, 1203, 2225, 2227, 2228, 0, 0, 0, 1)
        second = sbp.ROW.pack(gate, 0, 0, 0, 10466, 10467, 10469, 11441, 11443, 11444, 0, 0, 0, 1)
        return sbp.HEADER.pack(*header) + first + second

    def test_absolute_residue_uses_the_count_half(self):
        rows = sbp.decode(self.packet())["rows"]
        self.assertEqual([row["open_half"] for row in rows], [0, 0])
        self.assertEqual([row["close_half"] for row in rows], [1, 1])
        self.assertEqual([row["close_residue"] for row in rows], [35, 35])
        self.assertEqual([row["clocks"] for row in rows], [2045, 1945])

    def test_rejects_a_gate_outside_the_reciprocal_schedule(self):
        with self.assertRaisesRegex(ValueError, "Unexpected SBP1 gate"):
            sbp.decode(self.packet(gate=10472))

    def test_exact_gate_keeps_the_requested_cpu_half(self):
        header = list(sbp.HEADER.unpack_from(self.packet()))
        header[1] = 2
        first_close = 240 * sbp.CLOCKS
        ready = first_close // 2 + sbp.RECOVERED
        gate = ((ready + sbp.PERIOD - 1) // sbp.PERIOD) * sbp.CLOCKS + 55

        def taps(point):
            return tuple((point + offset) // 2 for offset in (0, 3, 6))

        def row(opening, close, target):
            return sbp.ROW.pack(target, 0, 0, 0, *taps(opening - 6), *taps(close), 0, 0, 0, 1)

        first = sbp.HEADER.pack(*header) + row(first_close - 1957, first_close, 0)
        observed = sbp.decode(first + row(gate, gate + 1961, gate))
        self.assertEqual(observed["phase_candidates"], [0])
        self.assertEqual(observed["rows"][1]["open_half"], 1)
        with self.assertRaisesRegex(ValueError, "opening missed the exact gate"):
            sbp.decode(first + row(gate + 1, gate + 1961, gate))

    def test_phase_bracket_accounts_for_a_displaced_anchor(self):
        displaced = dict(open_residue=59, close_residue=3, clocks=1960)
        earliest = dict(open_residue=59, close_residue=0, clocks=1957)
        late = dict(open_residue=59, close_residue=0, clocks=2053)
        self.assertEqual(sbp.phase_bracket([displaced, earliest, late]), [0])
        too_early = dict(open_residue=60, close_residue=0, clocks=1956)
        incompatible = dict(open_residue=59, close_residue=4, clocks=1961)
        self.assertEqual(sbp.phase_bracket([displaced, earliest, too_early]), [])
        self.assertEqual(sbp.phase_bracket([displaced, earliest, incompatible]), [])

    def test_count_pair_uses_the_selected_epoch(self):
        header = [0] * 34
        header[:6] = [0x53425031, 4, 0, 1, 1, sbp.ROW.size]
        # In the uninterrupted arm Count rolls over during boot.
        entry = (0, 0, 50, 51, 53, 1050, 1052, 1053, 0, 0, 0, 1)
        late = (0, 0, 1100, 1101, 1103, 2100, 2102, 2103, 0, 0, 0, 1)

        def arm(parameter, after):
            header[28:] = [0x41434331, 0xffffffe0, 0xfffffff0, after, 10, 11]
            return sbp.decode(sbp.HEADER.pack(*header) + sbp.ROW.pack(0, 0, *late) +
                              bytes((sbp.READS - 1) * sbp.ROW.size) +
                              sbp.ENTRY.pack(parameter, 0, *entry) +
                              sbp.EPOCH.pack(0x42454331, parameter, 0xa4001c00, *([0] * 10)))

        continuous = arm(sbp.EPOCH_UNBROKEN, 0xfffffff5)
        self.assertEqual(continuous["entry"]["continuous_first_to_close_clocks"], [2164, 2165])
        self.assertEqual(continuous["entry"]["continuous_first_to_close_signed_residues"], [-44, -43])
        self.assertEqual(continuous["rows"][0]["continuous_first_to_close_clocks"], [4264, 4265])
        self.assertEqual(continuous["entry"]["close_to_late_close_signed_residue"], -12)
        reset = arm(sbp.EPOCH_RESET, 1)
        self.assertEqual(reset["entry"]["absolute_close_signed_residue"], -11)
        self.assertEqual(reset["entry"]["raw_first_to_close_signed_residue"], 21)
