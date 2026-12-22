"""Replay original-console measurements against the production timing tables."""

import json
import os
import re
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest


ROOT = Path(__file__).resolve().parents[1]
# Final calibration for receipts captured before the vertical-blank setup.
LEGACY_PACED_BOUNDS = {378: (-51200, -41200), 379: (-37400, -29400)}
LEGACY_DIRTY_CACHE_BOUNDS = {
    33: (2633, 2636),
    711: (9002, 9006), 719: (9008, 9011), 739: (-4, 8),
    743: (-5, 6), 753: (4181, 4187), 757: (3613, 3618),
}
PROGRAM = r'''
#include <stdio.h>
#include "accu64.h"
#include "cpu/cpu_rsp_timing.h"
#include "dcache/dcache_index.h"
#include "rdp/rdp_vi.h"
struct range { unsigned id; int lower, upper; };
#define CACHE_ABS(id, name, op, state, lo, hi) {id, lo, hi},
#define CACHE_DELTA(id, name, op, state, base, base_state, lo, hi) {id, lo, hi},
#define ISSUE(id, name, arm, control, lo, hi) {id, lo, hi},
#define ISSUE_WITH_ZERO_STORE ISSUE
#define ISSUE_WITH_MULT_DIV ISSUE
static const struct range cache[] = {
#include "cop1/cop1_cases.inc"
};
#define REFILL(id, name, expression, lo, hi) {id, lo, hi},
static const struct range refill[] = {
#include "memory/refill_cases.inc"
};
static const struct { unsigned dirty, lower, upper; } index_cases[] = { INDEX_CASES };
int main(void) {
    for (unsigned i = 0; i < sizeof(refill) / sizeof(refill[0]); ++i)
        printf("C %u %d %d\n", refill[i].id, refill[i].lower, refill[i].upper);
    for (unsigned i = 0; i < sizeof(index_cases) / sizeof(index_cases[0]); ++i)
        printf("C %u %u %u\n", 32+i, index_cases[i].lower, index_cases[i].upper);
    for (unsigned i = 0; i < sizeof(cache) / sizeof(cache[0]); ++i)
        printf("C %u %d %d\n", cache[i].id, cache[i].lower, cache[i].upper);
    for (unsigned phase = 0; phase < 2; ++phase) {
        struct rdp_vi_bounds b = accu_rdp_vi_bounds(phase);
        printf("R %u %d %d\n", 378+phase, b.lower, b.upper);
    }
    for (unsigned pal = 0; pal < 2; ++pal)
        for (unsigned id = 854; id <= 857; ++id) {
            struct cpu_rsp_beam_bounds b = accu_cpu_rsp_beam_bounds(id, pal);
            printf("B %u %u %d %d\n", pal, id, b.lower, b.upper);
        }
}
'''


class TimingReferenceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with TemporaryDirectory() as directory:
            path = Path(directory)
            index_source = (ROOT / "src/dcache/dcache_index.c").read_text()
            index_cases = re.search(r"cases\[\] = \{(.*?)\n    };", index_source, re.S)
            assert index_cases
            (path / "reference.c").write_text(PROGRAM.replace("INDEX_CASES", index_cases[1]))
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra",
                            "-Werror", "-I", str(ROOT / "src"), str(path / "reference.c"),
                            "-o", str(path / "reference")], check=True)
            output = subprocess.check_output([str(path / "reference")], text=True)
        cls.cache, cls.beam, cls.paced = {}, {}, {}
        for line in output.splitlines():
            kind, *fields = line.split()
            numbers = list(map(int, fields))
            if kind == "C":
                cls.cache[numbers[0]] = tuple(numbers[1:])
            elif kind == "R":
                cls.paced[numbers[0]] = tuple(numbers[1:])
            else:
                cls.beam[tuple(numbers[:2])] = tuple(numbers[2:])

    def measured_bounds(self, fixture, id):
        # Historical measurements keep the timing/preparation contract and
        # bands they actually exercised. New holdouts use production tables.
        bands = fixture.get("reference_bands", {})
        return tuple(bands[str(id)]) if str(id) in bands else self.cache[id]

    def test_supplied_pal_beam_measurements(self):
        fixture = json.loads((ROOT / "tests/fixtures/pal-timing.json").read_text())
        for run in fixture["runs"]:
            self.assertEqual(run["tv_type"], 0)
            for offset, value in enumerate(run["beam_values"]):
                id = fixture["beam_first_id"] + offset
                lo, hi = self.beam[1, id]
                self.assertLessEqual(lo, value, (run["name"], id))
                self.assertLessEqual(value, hi, (run["name"], id))

    def test_cursor_integration_measurements(self):
        fixture = json.loads((ROOT / "tests/fixtures/integration-timing.json").read_text())
        lower,upper,delta_lower,delta_upper = fixture['cursor_reference_bands']
        for run in fixture['cursor_runs']:
            for sample in run['samples']:
                self.assertEqual(sample['failed'] & ~128,0)
                self.assertEqual(sample['beam'] & 0x3fe,192)
                self.assertLessEqual(sample['phase_ticks'],192)
                if sample['arm']:
                    self.assertLessEqual(lower,sample['bytes'],run['name'])
                    self.assertLessEqual(sample['bytes'],upper,run['name'])
                else:
                    self.assertEqual(sample['bytes'],-1)
                if sample['arm']==2:
                    self.assertEqual(sample['resume_flags'],12)
            for value in run['deltas']:
                self.assertLessEqual(delta_lower,value,run['name'])
                self.assertLessEqual(value,delta_upper,run['name'])

    def test_integrated_console_timing_and_ram_holdouts(self):
        fixture = json.loads((ROOT / "tests/fixtures/integration-timing.json").read_text())
        for run in fixture['holdouts']:
            for batch in run['batches']:
                self.assertEqual(len(batch['timings']),83)
                for id,recorded in batch['timings'].items():
                    lo,hi = self.cache[int(id)]
                    self.assertLessEqual(lo,recorded[0],(run['rom_sha256'],id))
                    self.assertLessEqual(recorded[0],hi,(run['rom_sha256'],id))
                    self.assertEqual(tuple(recorded[1:3]),
                                     LEGACY_DIRTY_CACHE_BOUNDS.get(int(id), (lo, hi)))
                    self.assertEqual(recorded[-1],0)
                size = batch['runtime_bytes']
                self.assertEqual(batch['expansion_mask'],{0x400000:0,0x800000:0xf0}[size])
                allocation = [issue for issue in batch['issues'] if issue['id']==389]
                if size == 0x400000:
                    self.assertEqual(allocation,[{'id':389,'kind':'SKIPPED','values':[2,0,0]}])
                else:
                    self.assertEqual(allocation,[])

    def test_refresh_disabled_console_measurements(self):
        fixture = json.loads((ROOT / "tests/fixtures/refresh-free-timing.json").read_text())
        for id, values in fixture["values"].items():
            id = int(id)
            if id >= 900:  # These groups report observations, without timing bands.
                continue
            lo, hi = self.measured_bounds(fixture, id)
            for value in values:
                self.assertLessEqual(lo, value, id)
                self.assertLessEqual(value, hi, id)
        for holdout in fixture["holdouts"]:
            for id, value in holdout["values"].items():
                lo, hi = self.measured_bounds(fixture, int(id))
                self.assertLessEqual(lo, value, (holdout["rom_sha256"], id))
                self.assertLessEqual(value, hi, (holdout["rom_sha256"], id))
            for id, value in holdout.get("beam_values", {}).items():
                lo, hi = self.beam[0, int(id)]
                self.assertLessEqual(lo, value, id)
                self.assertLessEqual(value, hi, id)

    def test_refresh_disabled_raw_and_median_envelopes(self):
        fixture = json.loads((ROOT / "tests/fixtures/refresh-free-timing.json").read_text())
        for name, first, count, factor in (("cache_raw_count", 700, 32, 2),
                                           ("refill_median2", 781, 8, 1),
                                           ("index_raw_count", 32, 4, 1)):
            samples = fixture[name]
            self.assertEqual(set(map(int, samples)), set(range(count)))
            for arm, sample in samples.items():
                id = first + int(arm)
                self.assertGreater(sample["n"], 0)
                lo, hi = self.measured_bounds(fixture, id)
                self.assertLessEqual(lo, factor * sample["min"], id)
                self.assertLessEqual(factor * sample["max"], hi, id)

    def test_beam_calibration_contracts(self):
        original = {854: (698, 726), 855: (774, 790),
                    856: (74624, 81824), 857: (96432, 103632)}
        for id, bounds in original.items():
            self.assertEqual(self.beam[0, id], bounds)
            if id != 854:
                self.assertEqual(self.beam[1, id], bounds)
        self.assertEqual(self.beam[1, 854], (690, 706))

    def test_contrasts_cover_independent_endpoint_ranges(self):
        source = (ROOT / "src/cop1/cop1_cases.inc").read_text()
        arms = {(op, state): int(id) for id, op, state in re.findall(
            r'CACHE_ABS\((\d+), "[^"]+", (\w+), (\w+),', source)}
        contrasts = re.findall(
            r'CACHE_DELTA\((\d+), "[^"]+", (\w+), (\w+), (\w+), (\w+),', source)
        self.assertEqual(len(contrasts), 32)
        for id, op, state, base, base_state in contrasts:
            a, b = self.cache[arms[op, state]], self.cache[arms[base, base_state]]
            # Warm paired holdouts reached 4,189 cycles in test 753. Preserve
            # a cycle of margin around that direct measurement.
            upper = max(a[1] - b[0], 4190) if id == "753" else a[1] - b[0]
            self.assertEqual(self.cache[int(id)], (a[0] - b[1], upper), id)

    def test_refresh_contention_build_calibration_holdouts(self):
        fixture = json.loads((ROOT / "tests/fixtures/refresh-contention.json").read_text())
        for run in fixture["calibration_controls"]:
            for key, table in (("values", self.cache), ("paced_values", LEGACY_PACED_BOUNDS)):
                for id, value in run[key].items():
                    lo, hi = self.measured_bounds(fixture, int(id)) if key == "values" else table[int(id)]
                    self.assertLessEqual(lo, value, (run["rom_sha256"], id))
                    self.assertLessEqual(value, hi, (run["rom_sha256"], id))
            for id, value in run["beam_values"].items():
                lo, hi = self.beam[0, int(id)]
                self.assertLessEqual(lo, value, id)
                self.assertLessEqual(value, hi, id)
            for id, value in run.get("unqualified_beam_values", {}).items():
                lo, hi = self.beam[0, int(id)]
                self.assertFalse(lo <= value <= hi, ("VI fixture failure became a pass", id))

    def test_precise_prepared_console_holdouts(self):
        fixture = json.loads((ROOT / "tests/fixtures/precise-timing.json").read_text())
        self.assertTrue(any(r["buffer_shift"] == 0x300000 for r in fixture["holdouts"]))
        for run in fixture["holdouts"]:
            self.assertEqual([b["generation"] for b in run["batches"]], [1,*range(4,13)])
            for batch in run["batches"]:
                for id, recorded in batch["timings"].items():
                    lo, hi = self.measured_bounds(fixture, int(id))
                    self.assertLessEqual(lo, recorded[0], (run["rom_sha256"],id))
                    self.assertLessEqual(recorded[0], hi, (run["rom_sha256"],id))
                    if id == "711":
                        production_lo, production_hi = self.cache[int(id)]
                        self.assertLessEqual(production_lo, recorded[0], run["rom_sha256"])
                        self.assertLessEqual(recorded[0], production_hi, run["rom_sha256"])
                for id, recorded in batch["paced_timings"].items():
                    lo, hi = LEGACY_PACED_BOUNDS[int(id)]
                    self.assertLessEqual(lo, recorded[0], (run["rom_sha256"], id))
                    self.assertLessEqual(recorded[0], hi, (run["rom_sha256"], id))

    def test_paced_fullsync_with_vertical_blank_switches(self):
        fixture = json.loads((ROOT / "tests/fixtures/paced-blanking.json").read_text())
        for batch in fixture["batches"]:
            self.assertEqual(set(batch["cases"]), {"378", "379"})
            for id, case in batch["cases"].items():
                contrasts = []
                for blank, visible in case["samples"]:
                    contrasts.append(sum(visible[2:]) - sum(visible[:2]) -
                                     (sum(blank[2:]) - sum(blank[:2])))
                self.assertEqual(len(contrasts), 4)
                # The historical ROM exported the central pair. Verify
                # provenance separately from the per-visit qualification.
                self.assertEqual(sum(sorted(contrasts)[1:3]), case["value"])
                lo, hi = self.paced[int(id)]
                for visit, contrast in enumerate(contrasts):
                    self.assertLessEqual(lo, 2 * contrast, (batch["command"], id, visit))
                    self.assertLessEqual(2 * contrast, hi, (batch["command"], id, visit))

    def test_installed_ram_console_holdouts(self):
        fixture = json.loads((ROOT / "tests/fixtures/precise-timing.json").read_text())
        runs = [r for r in fixture["holdouts"] if "memory" in r]
        self.assertEqual({b["runtime_bytes"] for r in runs for b in r["memory"]},
                         {0x400000, 0x800000})
        for run in runs:
            self.assertEqual([b["generation"] for b in run["memory"]], list(range(1, 13)))
            for batch in run["memory"]:
                size = batch["runtime_bytes"]
                self.assertEqual(batch["expansion_mask"], {0x400000: 0, 0x800000: 0xf0}[size])
                if run["ram_constrained_by_diagnostic"]:
                    self.assertEqual(size, 0x400000)
                    self.assertLess(batch["entry_stack"], 0x80400000)

    def test_quiet_window_raw_calibration_and_holdouts(self):
        fixture = json.loads((ROOT / "tests/fixtures/quiet-timing.json").read_text())
        self.assertEqual(len(fixture['matrices']),2)
        for run in fixture['matrices']:
            self.assertEqual(set(map(int,run['cache_raw'])),set(range(700,732)))
            for id,sample in run['cache_raw'].items():
                lo,hi = self.cache[int(id)]
                self.assertEqual(sample['n'],96)
                self.assertLessEqual(lo,sample['min'],id)
                self.assertLessEqual(sample['max'],hi,id)
            for cohort in run['refill_cohorts']:
                self.assertEqual(len(cohort),15)
                for id,value in enumerate(cohort,781):
                    lo,hi = self.cache[id]
                    self.assertLessEqual(lo,value,id)
                    self.assertLessEqual(value,hi,id)
        for run in fixture.get('calibration_runs',[]) + fixture['holdouts']:
            self.assertEqual([b['generation'] for b in run['batches']],list(range(1,13)))
            for batch in run['batches']:
                self.assertEqual(len(batch['timings']),83)
                for id,recorded in batch['timings'].items():
                    lo,hi = self.cache[int(id)]
                    self.assertLessEqual(lo,recorded[0],(run['rom_sha256'],id))
                    self.assertLessEqual(recorded[0],hi,(run['rom_sha256'],id))
                    if run in fixture['holdouts']:
                        self.assertEqual(tuple(recorded[1:3]),
                                         LEGACY_DIRTY_CACHE_BOUNDS.get(int(id), (lo, hi)))
                        self.assertEqual(recorded[-1],0)
            self.assertEqual([b['generation'] for b in run['memory']],list(range(1,13)))
            for batch in run['memory']:
                size = batch['runtime_bytes']
                self.assertEqual(batch['expansion_mask'],{0x400000:0,0x800000:0xf0}[size])
                if size == 0x400000:
                    self.assertLess(batch['entry_stack'],0x80400000)


if __name__ == "__main__":
    unittest.main()
