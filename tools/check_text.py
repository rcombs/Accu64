#!/usr/bin/env python3
"""Validate a complete Accu64 USB or ISViewer transcript."""

import argparse
import json
from collections import Counter
from pathlib import Path
import re


BEGIN = re.compile(r"ACCU64/1 BEGIN (\d+) (\d+)")
END = re.compile(r"ACCU64/1 END (\d+)")
ROW = re.compile(r"ACCU64/1 (\d+) (MATCH|DIFFERENT|PENDING|OBSERVED|SKIPPED|FAULT|EXPECTED|TIMING_MATCH|TIMING|MATCH_EXPECTED|TIMING_MATCH_EXPECTED) (.+)")
ON_DEMAND_IDS = frozenset({37, 38, 39, 233, 559, 1050, 1360, 1361, 1362}) | frozenset(range(514, 519)) | frozenset(range(570, 578)) | frozenset(range(580, 586)) | frozenset(range(1340, 1347))
ON_DEMAND_IDS |= frozenset({417, 1524, 1528, 1530, 1531}) | frozenset(range(412, 416)) | frozenset(range(824, 854))
ROM_PROBE_IDS = range(1400, 1517)
EXPANSION_IDS = frozenset({387, 389, 390, 391, 858, 1035, 1036, 1037, 1044, 1045, 1047,
                           1048, 1049, 1050, 1106, 1107, 1108, 1112, 1462, 1463, 1505, 1512, 1527}) | frozenset(range(393, 400))
TEST_POLICY = json.loads((Path(__file__).resolve().parent / "data/test_policy.json").read_text())["tests"]
# Keep historical IDs above for archived ROMs; current policies belong to descriptors.
ON_DEMAND_IDS |= frozenset(row["id"] for row in TEST_POLICY if row["on_demand"])
EXPANSION_IDS |= frozenset(row["id"] for row in TEST_POLICY if row["expansion"])
FAST_SKIP_IDS = frozenset(row["id"] for row in TEST_POLICY if row["flags"] & 2)
COLD_RESTART_IDS = frozenset(row["id"] for row in TEST_POLICY if row["flags"] & 4)
HISTORICAL_FAST_SKIP_IDS = frozenset(range(412, 416)) | frozenset(range(824, 836))


def batches(text):
    active = None
    ready = []
    for line in text.splitlines():
        if hit := BEGIN.fullmatch(line.strip()):
            generation, count = map(int, hit.groups())
            active = generation, count, {}
        elif hit := END.fullmatch(line.strip()):
            if active is None:
                continue
            generation, count, rows = active
            if int(hit[1]) != generation or count != len(rows):
                raise ValueError("Accu64 batch has mismatched generation or row count")
            ready.append((generation, rows))
            active = None
        elif active is not None and (hit := ROW.fullmatch(line.strip())):
            id, kind, body = int(hit[1]), hit[2], hit[3]
            if not 1 <= id <= 65535 or id in active[2]:
                raise ValueError(f"Invalid or duplicate test ID {id}")
            fields = body.split(None, 5 if kind in ("TIMING", "TIMING_MATCH", "TIMING_MATCH_EXPECTED") else 3)
            if len(fields) != (6 if kind in ("TIMING", "TIMING_MATCH", "TIMING_MATCH_EXPECTED") else 4):
                raise ValueError(f"Test {id} has no complete result")
            try:
                values = tuple(int(x, 10 if kind in ("TIMING", "TIMING_MATCH", "TIMING_MATCH_EXPECTED") else 16) for x in fields[:-1])
            except ValueError as exc:
                raise ValueError(f"Test {id} has invalid result words") from exc
            if kind in ("TIMING", "TIMING_MATCH", "TIMING_MATCH_EXPECTED"):
                value, lo, hi, offset, outside = values
                bound = value - lo if value < lo else value - hi if value > hi else 0
                if lo > hi or offset != value - (lo + (hi-lo)//2) or outside != bound:
                    raise ValueError(f"Test {id} has inconsistent timing")
            elif (any(value < 0 or value >= 1 << 32 for value in values)
                  or kind in ("MATCH", "MATCH_EXPECTED") and values[0] != values[1]
                  or kind == "DIFFERENT" and values[0] == values[1]):
                raise ValueError(f"Test {id} has inconsistent result words")
            active[2][id] = (kind, values, fields[-1])
    if not ready:
        raise ValueError("No complete Accu64 batch")
    return ready


def issues(rows, allowed_boot=(), allow_fast=False, require_reset_vi=False):
    bad = []
    base_ram = rows.get(160, ())[:2] == ("OBSERVED", (0x400000, 0, 0))
    tv_type = rows.get(161, ())[:2]
    for id, (kind, values, name) in rows.items():
        if kind == "EXPECTED" and (id != 1 or (values[0] >> 2) & 31 != 9):
            bad.append((id, "UNEXPECTED EXCEPTION", values, name))
        if id in allowed_boot:
            continue
        if 554 <= id <= 558 and kind == "SKIPPED" and (values[0] & ~0xF, *values[1:]) == (0x800, 0, 0):
            continue  # The SI burst case requires more supported controllers.
        # Archived reports can include the deprecated ID 1104.
        manual = (306 <= id <= 308 or 1102 <= id <= 1105 or 1113 <= id <= 1124
                  or 1148 <= id <= 1150
                  or id in (1107, 1110, 1111, 1126, 1127, 1258, 1259)
                  or id in (1251, 1294, 1295) or 1298 <= id <= 1300
                  or 1268 <= id <= 1275 or 1289 <= id <= 1290
                  or 1320 <= id <= 1338 or id == 1109)
        if (manual or id in COLD_RESTART_IDS) and kind == "SKIPPED" and values == (0x40000, 0, 0):
            continue
        if id == 1235 and kind == "SKIPPED" and values == (0x80000, 0, 0):
            continue  # Targeted free-running Count rollover can take a full lap.
        if (id in ON_DEMAND_IDS or id in ROM_PROBE_IDS) and kind == "SKIPPED" and values == (0x100000, 0, 0):
            continue
        if (id in ROM_PROBE_IDS or id in (1346, 1525, 1526)) and kind == "SKIPPED" and values == (0x80000, 0, 0):
            continue
        if 589 <= id <= 595 and kind == "SKIPPED" and values == (0x2000000, 0, 0):
            continue  # No recognized cartridge EEPROM.
        if id in (1353, 1354, 1356, 1357, 1358, 1359, 1360) and kind == "SKIPPED" and values == (0x1000000, 0, 0):
            continue  # The selected loader or video region cannot supply this boot fixture.
        if (kind == "SKIPPED" and values == (0x10000000, 0, 0)
                and tv_type in (("OBSERVED", (0, 0, 0)), ("OBSERVED", (2, 0, 0)))):
            continue  # The fixture declares a region restriction and the TV type is non-NTSC.
        if base_ram and id in EXPANSION_IDS and kind == "SKIPPED" and values == (0x200000, 0, 0):
            continue
        if (allow_fast and (id in FAST_SKIP_IDS or id in HISTORICAL_FAST_SKIP_IDS)
                and kind == "SKIPPED" and values == (0x20000, 0, 0)):
            continue
        if kind in ("DIFFERENT", "PENDING", "SKIPPED", "FAULT") or kind in ("TIMING", "TIMING_MATCH", "TIMING_MATCH_EXPECTED") and values[-1]:
            bad.append((id, kind, values, name))
    # Archived ROMs reported the cleanup witness separately as ID 2.
    boot_probe = len(rows) == 1 and 1350 <= next(iter(rows)) <= 1359
    if not boot_probe and (rows.get(1, ("",))[0] != "EXPECTED" or (2 in rows and rows[2][0] != "MATCH")):
        bad.append((1, "RECOVERY CONTROL INCOMPLETE", (), "Expected BREAK and cleanup"))
    if require_reset_vi:
        for id, expected, register in ((183, 0, "VI_V_SYNC"),
                                       (184, 0x7ff, "VI_H_SYNC"), (185, 0, "VI_LEAP")):
            kind, values, name = rows.get(id, ("", (), register))
            if kind not in ("MATCH", "OBSERVED") or values[0] != expected:
                bad.append((id, "RESET VI MISMATCH", (*values[:1], expected), name))
    return bad


def outcome(row):
    kind, values, name = row
    kind = {"MATCH_EXPECTED": "MATCH", "TIMING_MATCH_EXPECTED": "TIMING_MATCH"}.get(kind, kind)
    if kind in ("TIMING", "TIMING_MATCH", "TIMING_MATCH_EXPECTED"):
        values = (*values[1:3], values[-1] == 0)
    elif kind == "OBSERVED":
        values = ()
    elif kind == "EXPECTED":
        # BREAK defines neither BadVAddr nor the pending interrupt bits.
        values = (values[0] & 0x8000007C, values[1])
    return kind, values, name


def changed_outcomes(reference, candidate):
    for id in sorted(reference.keys() | candidate.keys()):
        before, after = reference.get(id), candidate.get(id)
        if before is None or after is None or outcome(before) != outcome(after):
            yield id, before, after


def timing_observations(rows):
    for test_id, (kind, values, name) in rows.items():
        if kind not in ("OBSERVED", "TIMING_MATCH", "TIMING_MATCH_EXPECTED"):
            continue
        if kind == "OBSERVED" and 412 <= test_id <= 416:
            yield test_id, None, values[0], name
        elif kind == "OBSERVED" and 520 <= test_id <= 529:
            word = values[0]
            yield test_id, word >> 24, word & 0xFFFFFF, name
        elif kind == "OBSERVED" and (570 <= test_id <= 574 or 580 <= test_id <= 584):
            word = values[0]
            yield test_id, word >> 24, word & 0xFFFFFF, name
        elif 900 <= test_id <= 998 or 700 <= test_id <= 798 and name.startswith("mem."):
            word = values[0]
            slot = test_id - (900 if test_id >= 900 else 700)
            delta = (slot <= 71 and slot % 6 >= 4 or
                     slot >= 75 and (slot - 75) % 6 >= 4)
            if kind == "OBSERVED" and delta and word & 0x80000000:
                word -= 1 << 32
            yield test_id, "memory", word, name
        elif name.startswith("refresh.") and (1100 <= test_id <= 1129 or 1200 <= test_id <= 1229):
            word = values[0]
            if (kind == "OBSERVED" and (test_id - (1200 if test_id >= 1200 else 1100)) % 6 >= 4
                    and word & 0x80000000):
                word -= 1 << 32
            yield test_id, "memory", word, name
        elif 800 <= test_id <= 853 or 860 <= test_id <= 889:
            word = values[0]
            delta = (800 <= test_id <= 847 and (test_id - 800) % 6 >= 4
                     or 860 <= test_id <= 883 and (test_id - 860) % 6 >= 4)
            if kind == "OBSERVED" and delta and word & 0x80000000:
                word -= 1 << 32
            yield test_id, "memory", word, name


def reference_timings(rows, reference_rows):
    """Report deviations for DAC, matching PIF, and signed memory timings."""
    profiles = {}
    for reference in reference_rows:
        for test_id, mask, value, _ in timing_observations(reference):
            profiles.setdefault((test_id, mask), []).append(value)
    for test_id, mask, observed, name in timing_observations(rows):
        context = f"{test_id} {name}"
        if mask == "memory":
            context += " Count" if 772 <= test_id <= 774 or 972 <= test_id <= 974 or 848 <= test_id <= 853 or 884 <= test_id <= 889 else " Count/window"
        elif mask is not None:
            context += f" mask {mask:x} Count"
        else:
            context += " Count/frame"
        samples = profiles.get((test_id, mask))
        lower, upper = (min(samples), max(samples)) if samples else (observed, observed)
        delta = observed - (lower + (upper - lower) // 2)
        outside = observed - lower if observed < lower else observed - upper if observed > upper else 0
        if mask is None:
            measure = f"{observed / 65536:.6f}"
            range_text = f"{lower / 65536:.6f}–{upper / 65536:.6f}"
            offsets = f"offset {delta / 65536:+.6f} outside {outside / 65536:+.6f}"
        else:
            measure = str(observed)
            range_text = f"{lower}–{upper}"
            offsets = f"offset {delta:+d} outside {outside:+d}"
        suffix = f"range {range_text} {offsets}" if samples else "(no matching reference)"
        yield f"{context} {measure} {suffix}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("transcript", type=Path)
    parser.add_argument("--rows", type=int, help="Require this number of declared test IDs")
    parser.add_argument("--generation", type=int, help="Check this generation instead of all completed batches")
    parser.add_argument("--compare-runs", action="store_true",
                        help="Compare each full-batch outcome to the first batch in the transcript")
    parser.add_argument("--timing-reference", type=Path, action="append", default=[],
                        help="Compare PIF, DAC and memory observations to console transcripts")
    parser.add_argument("--allow-everdrive-boot", type=int, action="append", default=[],
                        help="Name one known EverDrive-only boot exception by ID")
    parser.add_argument("--allow-fast-mode", action="store_true",
                        help="Accept Fast suite omissions from current and historical ROMs")
    parser.add_argument("--require-reset-vi", action="store_true",
                        help="Require ELF-entry V_SYNC, H_SYNC and LEAP to match the reset values")
    a = parser.parse_args()
    if any(not 100 <= id < 200 for id in a.allow_everdrive_boot):
        parser.error("Only explicit boot IDs 100–199 can be excepted")
    try:
        reports = batches(a.transcript.read_text(errors="replace"))
        reference_rows = [rows for file in a.timing_reference
                          for _, rows in batches(file.read_text(errors="replace"))]
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    selected = [batch for batch in reports if a.generation is None or batch[0] == a.generation]
    if not selected:
        parser.error(f"Generation {a.generation} is missing")
    if a.compare_runs and (len(selected) < 2 or len({g for g, _ in selected}) != len(selected)):
        parser.error("Run comparison needs at least two distinct batch generations")
    first_generation, first_rows = selected[0]
    failed = False
    for generation, rows in selected:
        if a.rows is not None and len(rows) != a.rows:
            parser.error(f"Expected {a.rows} rows, got {len(rows)} in batch {generation}")
        print(f"Batch {generation}, {len(rows)} tests: {dict(Counter(r[0] for r in rows.values()))}")
        mismatches = issues(rows, a.allow_everdrive_boot, a.allow_fast_mode, a.require_reset_vi)
        for id, kind, value, name in mismatches:
            print(id, kind, name, value)
        if a.compare_runs and generation != first_generation:
            changes = list(changed_outcomes(first_rows, rows))
            sample_changes = Counter(rows[id][0] for id in first_rows.keys() & rows.keys()
                                     if first_rows[id][0] == rows[id][0] and first_rows[id] != rows[id])
            print(f"Compared with batch {first_generation}: {len(changes)} changed outcomes, "
                  f"{sample_changes['TIMING']} changed timing rows, "
                  f"{sample_changes['OBSERVED']} changed observations")
            for id, before, after in changes:
                print(f"{id} changed from {before} to {after}")
            failed |= bool(changes)
        if reference_rows:
            for row in reference_timings(rows, reference_rows):
                print(row)
        failed |= bool(mismatches)
    return failed


if __name__ == "__main__":
    raise SystemExit(main())
