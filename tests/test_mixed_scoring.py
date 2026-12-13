"""Check behavior/timing classification and the measurement exported for mixed tests."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

from tools import check_text, decode, decode_video


ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "report.h"
#include "probe_timing.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static void test_collector(void)
{
    struct accu_result result;
    accu_timing_reset();
    assert(accu_timing_in_range(150, 100, 200));
    assert(!accu_timing_at_most(205, 200));
    accu_exact_scored(&result, 4, 4);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_TIMING_MATCH && accu_outside(&result) == 5);
    accu_exact_scored(&result, 12, 4);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_DIFFERENT && result.value == 8);
    accu_skip(&result, 1);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_SKIPPED);
    accu_timing_reset();
    accu_exact_scored(&result, 4, 4);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_DIFFERENT && result.value == 4);
    accu_exact(&result, 0, 0);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_EQUAL);

    assert(accu_timing_overlaps(90, 110, 100, 200));
    const struct accu_result accepted = accu_timing_checkpoint();
    assert(!accu_timing_overlaps(-110, -90, 100, 200));
    accu_timing_restore(accepted);
    accu_exact(&result, 0, 0);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_TIMING_MATCH && !accu_outside(&result));

    accu_timing_reset();
    accu_timing_relative();
    assert(!accu_timing_in_range(220, 100, 200));
    assert(!accu_timing_in_range(5, -1, 1));
    accu_exact_scored(&result, 32, 32);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_TIMING_MATCH && result.value == 4000000);
    assert(!result.lower && !result.upper);

    accu_timing_reset();
    assert(accu_timing_at_least(150, 100));
    assert(accu_timing_at_most(150, 200));
    accu_exact(&result, 0, 0);
    accu_timing_finish(&result);
    assert(result.value == 0 && result.lower == 0 && result.upper == 0);
    assert(!accu_timing_at_least(97, 100));
    assert(!accu_timing_at_most(203, 200));
    accu_exact_scored(&result, 4, 4);
    accu_timing_finish(&result);
    assert((int32_t)result.value == -3); // Equal misses keep the first sign.

    accu_timing_reset();
    accu_timing_relative();
    assert(!accu_timing_in_range(9000000, 0, 1));
    accu_exact_scored(&result, 4, 4);
    accu_timing_finish(&result);
    assert((int32_t)result.value == INT32_MAX); // Saturated transport, still a failure.

    struct accu_result samples[3];
    accu_timing(&samples[0], 95, 100, 200);
    accu_timing(&samples[1], 150, 100, 200);
    accu_timing(&samples[2], 210, 100, 200);
    accu_timing_reset();
    assert(!accu_timing_require(samples, 3, 2));
    accu_exact_scored(&result, 2, 2);
    accu_timing_finish(&result);
    assert(result.kind == ACCU_TIMING_MATCH && accu_outside(&result) == -5);
    accu_timing(&samples[2], 150, 100, 200);
    accu_timing_reset();
    assert(accu_timing_require(samples, 3, 2));
    accu_exact(&result, 0, 0);
    accu_timing_finish(&result);
    assert(!accu_outside(&result));

    // A shared median helper must preserve odd/even and duplicate brackets.
    uint32_t seed = 1;
    for (unsigned trial = 0; trial < 1000; ++trial) {
        struct signed_window windows[8];
        const unsigned count = 1 + trial % 8;
        for (unsigned i = 0; i < count; ++i) {
            seed = seed * 1664525u + 1013904223u;
            windows[i].lo = (int32_t)(seed % 31) - 15;
            windows[i].hi = windows[i].lo + (seed >> 8) % 7;
        }
        const struct signed_window band = {-2, 4};
        const bool expected = accu_probe_median_overlaps(windows, count, band);
        accu_timing_reset();
        assert(accu_score_median_overlaps(windows, count, band) == expected);
        result = accu_timing_checkpoint();
        assert(result.kind == ACCU_TIMING && !accu_outside(&result) == expected);
    }
    accu_timing_reset();
}

int main(void)
{
    test_collector();
    struct accu_test test = {.id = 796};
    struct accu_row rows[3] = {{.test = &test}, {.test = &test}, {.test = &test}};
    struct accu_result *timing = &rows[0].result;
    accu_exact(timing, 0, 0);
    accu_timing_check(timing, 350, 348, 356);
    accu_timing_check(timing, 90, 95, 420);
    accu_timing_check(timing, 3090, 2700, 3050);
    accu_timing_check(timing, 530, 240, 530);
    assert(timing->kind == ACCU_TIMING_MATCH && timing->value == 3090);
    assert(timing->lower == 2700 && timing->upper == 3050);
    assert(accu_outside(timing) == 40);
    // A larger early miss replaces a late miss, retaining its own bounds.
    accu_timing_check(timing, -100, -4, 4);
    assert((int32_t)timing->value == -100 && accu_outside(timing) == -96);
    accu_timing_check(timing, 100, -4, 4);
    assert((int32_t)timing->value == -100); // First on ties.

    struct accu_result *behavior = &rows[1].result;
    accu_exact(behavior, 4, 0);
    accu_timing_check(behavior, 3090, 2700, 3050);
    assert(behavior->kind == ACCU_DIFFERENT && behavior->value == 4);

    struct accu_result *passing = &rows[2].result;
    accu_exact(passing, 0, 0);
    accu_timing_check(passing, 348, 348, 356);
    accu_timing_check(passing, 356, 348, 356);
    assert(passing->kind == ACCU_TIMING_MATCH && !accu_outside(passing));
    const struct accu_summary s = accu_summarize(rows, 3);
    assert(s.passed == 1 && s.failed == 2);
    assert(s.counts[SUMMARY_DIFFERENT] == 1 && s.counts[SUMMARY_MATCH] == 2);
    assert(s.counts[SUMMARY_TIMING_IN] == 1 && s.counts[SUMMARY_TIMING_OUT] == 1);

    struct accu_result extreme = {0};
    accu_timing_check(&extreme, INT32_MIN, INT32_MAX, INT32_MAX);
    assert(accu_outside(&extreme) == -4294967295LL);
    accu_timing_check(&extreme, INT32_MAX, INT32_MIN, INT32_MIN);
    assert((int32_t)extreme.value == INT32_MIN);
    accu_skip(&extreme, 1);
    accu_timing_check(&extreme, 10, 0, 1);
    assert(extreme.kind == ACCU_SKIPPED);
    extreme.kind = ACCU_FAULT;
    accu_timing_check(&extreme, 10, 0, 1);
    assert(extreme.kind == ACCU_FAULT);
    uint8_t detail[ACCU_PACKET_MAX] = {0}, summary[ACCU_PACKET_MAX] = {0};
    rows[1].test = &(struct accu_test){.id = 797};
    rows[2].test = &(struct accu_test){.id = 798};
    accu_packet(detail, rows, 3, 0, 1, 1);
    accu_summary_packet(summary, &s, 1, "Git 1234567");
    assert(fwrite(detail, sizeof detail, 1, stdout) == 1);
    assert(fwrite(summary, sizeof summary, 1, stdout) == 1);
    return 0;
}
'''


class MixedScoringTests(unittest.TestCase):
    def test_mixed_results_preserve_functional_failures_and_timing_magnitude(self):
        with TemporaryDirectory() as tmp:
            source = Path(tmp) / "mixed.c"
            binary = Path(tmp) / "mixed"
            source.write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), str(source), str(ROOT / "src/report.c"),
                            "-o", str(binary)], check=True)
            data = subprocess.run([str(binary)], check=True, capture_output=True).stdout
        page = decode.decode(data[:decode.PAGE_BYTES])
        summary = decode.decode(data[decode.PAGE_BYTES:])
        first, behavior, passing = page["results"]
        self.assertEqual(first["exact"], "match")
        self.assertEqual((first["kind"], first["outside"]), ("timing", -96))
        self.assertEqual(behavior["kind"], "different")
        self.assertEqual(passing["exact"], "match")
        self.assertEqual(passing["outside"], 0)
        self.assertEqual(summary["total"], 3)
        self.assertEqual(sum(summary["counts"].values()), 5)
        self.assertEqual(decode_video.result_counts(page["results"]), summary["counts"])

    def test_text_mixed_result_preserves_timing_validation(self):
        text = ("ACCU64/1 BEGIN 1 1\n"
                "ACCU64/1 796 TIMING_MATCH 90 95 420 -167 -5 mixed test\n"
                "ACCU64/1 END 1\n")
        rows = dict(check_text.batches(text))[1]
        self.assertEqual(rows[796][0], "TIMING_MATCH")
        self.assertEqual(rows[796][1][-1], -5)
        self.assertTrue(any(issue[0] == 796 for issue in check_text.issues(rows)))
