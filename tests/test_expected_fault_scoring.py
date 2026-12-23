"""Exercise handled-exception accounting through the C reporter and both decoders."""

import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import check_text, decode, decode_video

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "report.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    _Static_assert(sizeof(struct accu_result) == 16, "result ABI");
    struct accu_test tests[4] = {{.id=1}, {.id=1610}, {.id=2437}, {.id=1600}};
    struct accu_row rows[4] = {{.test=&tests[0]}, {.test=&tests[1]},
                               {.test=&tests[2]}, {.test=&tests[3]}};
    rows[0].result = (struct accu_result){ACCU_EXPECTED_FAULT, 36, 0x80001000, 0};
    accu_timing_reset();
    accu_record_handled_exception();
    accu_record_handled_exception();
    accu_exact(&rows[1].result, 0, 0);
    accu_handled_exception_finish(&rows[1].result);
    assert(rows[1].result.kind == ACCU_MATCH_EXPECTED);
    accu_exact(&rows[2].result, 0, 0);
    accu_timing_check(&rows[2].result, 29, 28, 29);
    accu_timing_finish(&rows[2].result);
    accu_handled_exception_finish(&rows[2].result);
    assert(rows[2].result.kind == ACCU_TIMING_MATCH_EXPECTED);
    assert(accu_has_timing(&rows[2].result));
    accu_timing_reset();
    accu_exact(&rows[3].result, 0, 0);
    accu_handled_exception_finish(&rows[3].result);
    assert(rows[3].result.kind == ACCU_EQUAL); /* No leak to the next invocation. */

    struct accu_result bad[] = {
        {ACCU_DIFFERENT, 1, 0, 0}, {ACCU_FAULT, 36, 0, 0},
        {ACCU_SKIPPED, 1, 0, 0}, {ACCU_PENDING, 0, 0, 0},
        {ACCU_OBSERVED, 0, 0, 0}, {ACCU_TIMING_MATCH, 30, 28, 29},
        {ACCU_EXPECTED_FAULT, 36, 0x80001000, 0},
    };
    accu_record_handled_exception();
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        const unsigned kind = bad[i].kind;
        accu_handled_exception_finish(&bad[i]);
        assert(bad[i].kind == kind); /* Never turn failure/observation into success. */
    }
    const struct accu_summary s = accu_summarize(rows, 4);
    assert(s.total == 4 && s.passed == 4 && !s.failed);
    assert(s.counts[SUMMARY_EXPECTED] == 3 && s.counts[SUMMARY_MATCH] == 3);
    assert(s.counts[SUMMARY_TIMING_IN] == 1);
    uint8_t packet[ACCU_PACKET_MAX] = {0};
    accu_packet(packet, rows, 4, 0, 1, 42);
    assert(fwrite(packet, sizeof packet, 1, stdout) == 1);
    accu_summary_packet(packet, &s, 42, "Git 1234567");
    assert(fwrite(packet, sizeof packet, 1, stdout) == 1);
    const struct accu_export_identity identity = {.build="Git 1234567"};
    accu_summary_identified(packet, &s, 42, &identity);
    assert(fwrite(packet, sizeof packet, 1, stdout) == 1);
}
'''


class ExpectedFaultScoringTests(unittest.TestCase):
    def test_c_report_and_optical_component_counts(self):
        with TemporaryDirectory() as tmp:
            source, binary = Path(tmp) / "expected.c", Path(tmp) / "expected"
            source.write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), str(source), str(ROOT / "src/report.c"),
                            "-o", str(binary)], check=True)
            data = subprocess.check_output([str(binary)])
        detail, plain, identified = [decode.decode(data[i:i + decode.PAGE_BYTES])
                                     for i in range(0, len(data), decode.PAGE_BYTES)]
        outer, exact, timing, normal = detail["results"]
        self.assertEqual((outer["kind"], outer["cause"], outer["epc"]),
                         ("expected_fault", 36, 0x80001000))
        self.assertEqual((exact["kind"], exact["expected"]), ("match", 0))
        self.assertTrue(exact["expected_exception"])
        self.assertEqual((timing["kind"], timing["exact"], timing["outside"]), ("timing", "match", 0))
        self.assertTrue(timing["expected_exception"])
        self.assertNotIn("expected_exception", normal)
        self.assertEqual(plain["counts"]["expected_fault"], 3)
        self.assertEqual(sum(plain["counts"].values()), 7)
        self.assertEqual(plain["counts"], identified["counts"])
        self.assertEqual(identified["identity"]["build"], "Git 1234567")
        self.assertEqual(decode_video.result_counts(detail["results"]), plain["counts"])
        collector = decode_video.Collector()
        collector.add(detail, 0)
        collector.add(identified, 1)
        report, = collector.report()
        self.assertTrue(report["complete"])
        self.assertTrue(report["consistent"])
        # The new overlaps require the new summary semantics; legacy readers reject them.
        legacy = bytearray(data[decode.PAGE_BYTES:2 * decode.PAGE_BYTES])
        legacy[4] = 3
        end = decode.SUMMARY_SIZES[3] - 4
        legacy[end:end + 4] = struct.pack(">I", zlib.crc32(legacy[:end]))
        with self.assertRaisesRegex(ValueError, "mixed assessments"):
            decode.decode(legacy)

    def test_text_credit_retains_validation_and_baseline_comparison(self):
        rows = dict(check_text.batches(
            "ACCU64/1 BEGIN 1 4\n"
            "ACCU64/1 1 EXPECTED 00000024 80001000 00000000 BREAK\n"
            "ACCU64/1 1610 MATCH_EXPECTED 00000000 00000000 00000000 overflow\n"
            "ACCU64/1 2437 TIMING_MATCH_EXPECTED 29 28 29 1 0 return\n"
            "ACCU64/1 1600 MATCH 00000000 00000000 00000000 normal\n"
            "ACCU64/1 END 1\n"))[1]
        self.assertFalse(check_text.issues(rows))
        self.assertEqual(check_text.outcome(rows[1610]),
                         check_text.outcome(("MATCH", *rows[1610][1:])))
        failed = dict(rows)
        failed[2437] = ("TIMING_MATCH_EXPECTED", (30, 28, 29, 2, 1), "return")
        self.assertTrue(any(row[0] == 2437 for row in check_text.issues(failed)))
        with self.assertRaisesRegex(ValueError, "inconsistent result"):
            check_text.batches("ACCU64/1 BEGIN 1 1\n"
                               "ACCU64/1 3 MATCH_EXPECTED 1 0 0 bad\nACCU64/1 END 1\n")
