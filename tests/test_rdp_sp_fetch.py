import unittest

from tools.check_rdp_sp_fetch import ID, RUNS, attach_fetch_diagnostics, final_cursor_edge, parse


class MatchedEndDiagnosticsTests(unittest.TestCase):
    def test_final_cursor_edge_with_halted_arm_step(self):
        active = dict(lo=67591, hi=67593, cursor_count=[67593, 67608],
                      before=dict(current=0x270AD0), after=dict(current=0x270B70))
        halted = dict(lo=67591, hi=67593, cursor_count=[67593, 67606],
                      before=dict(current=0x2710F0), after=dict(current=0x271140))
        runs = [dict(offers=[dict(after=dict(current=0x270AD0)), active]),
                dict(offers=[halted])]
        self.assertTrue(final_cursor_edge(runs))
        halted["before"]["current"] = halted["after"]["current"]
        self.assertTrue(final_cursor_edge(runs))
        halted["before"]["current"] -= 88
        self.assertFalse(final_cursor_edge(runs))
        halted["before"]["current"] = 0x2710F0
        halted["cursor_count"] = [67612, 67625]
        self.assertFalse(final_cursor_edge(runs))

    def test_mixed_result_preserves_final_offer_and_completion(self):
        lines = ["ACCU64/1 BEGIN 1 1",
                 "ACCU64/1 1157 TIMING_MATCH 0 0 0 +0 +0 rdp.dma-fetch-matched-end"]
        for arm in range(RUNS):
            lines.append(f"ACCU64/1 RDPDMAFETCHLAST {ID} 0 {arm} 279400 0 c0 184 "
                         "67590 67596 67598 271d70 271d70 270c10 270c10 67600 67613 160 0 0")
            lines.append(f"ACCU64/1 RDPDMAFETCHCOMPLETE {ID} 0 {arm} 9 275812 275856 293216 293238 271d70 80 20 0")
        lines.append("ACCU64/1 END 1")
        _, result, records = parse("\n".join(lines) + "\n", 1)
        self.assertEqual(result[0], "TIMING_MATCH")
        runs = [
            dict(source=0x279400, horizontal=0, beam_start=192, beam_dp=388, failed=0,
                 offers=[dict(target=67590, end=0x271D70, lo=67596, hi=67598, cursor_count=[67600, 67613],
                              before=dict(current=0x270C10),
                              after=dict(current=0x270C10, end=0x271D70, status=0x160, mi=0))],
                 count=9, fetched_lo=275812, fetched_hi=275856, dp_lo=293216, dp_hi=293238,
                 terminal=dict(current=0x271D70, status=0x80, mi=0x20))
            for _ in range(RUNS)
        ]
        attach_fetch_diagnostics(records, [{"runs": runs}])
        self.assertEqual(runs[0]["last_trace"]["cursor_hi"], 67613)
        self.assertEqual(runs[0]["complete_trace"]["current"], 0x271D70)
        records["LAST"][ID, 0, 0]["after_current"] += 8
        with self.assertRaisesRegex(ValueError, "final offer diagnostics disagree"):
            attach_fetch_diagnostics(records, [{"runs": runs}])
