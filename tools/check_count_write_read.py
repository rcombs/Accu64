#!/usr/bin/env python3
"""Decode the independent launch phase and CP0 Count labels in Accu64 #1512."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">36I")
ROW = struct.Struct(">26I")
VISIBILITY_ROW = struct.Struct(">36I")
VISITS, MODES, READS, SLIDES = 12, 7, 4, 6
VISIBILITY_VISITS, VISIBILITY_MODES = 8, 4
GAPS = (0, 1, 2, 3, 5, 8)
CASES = MODES * READS * SLIDES
LEGACY_ROWS = VISITS * CASES
MAX_LEGACY_ROWS = LEGACY_ROWS + 2 * CASES
MODE_NAMES = ("no_write", "write_0", "write_1", "write_2", "wrap_0", "wrap_1", "wrap_2")
READ_NAMES = ("dependent", "independent", "same_word", "next_word")
SHORT = (36, 35, 67, 67)
WORD, NEXT = 0x13572468, 0x89abcdef
DEVICE_FIELDS = (
    "vi h_start v_start ai_control ai_len ai_status sp dp_current dp_end dp_status mi pi si refresh"
).split()


def delta(a, b):
    return (a - b) & 0xffffffff


def signed_delta(a, b):
    return delta(a + 0x80000000, b) - 0x80000000


def aperture(words):
    early, opening, close, tail, word, second = words
    opening_half = 3 - delta(opening, early)
    closing_half = delta(tail, close)
    return dict(early=early, opening=opening, close=close, tail=tail, word=word, second=second,
                opening_half=opening_half, closing_half=closing_half,
                cycles=2 * delta(close, opening) + closing_half - opening_half,
                count_label_residue=(2 * opening + opening_half) % 3,
                rollover=close < opening)


def elapsed(start, start_half, end, end_half):
    return 2 * delta(end, start) + end_half - start_half


def launch_phase(first, second, pre, pre_half):
    """Infer phase relative to the short quiet LW within one Count epoch."""
    if any(a[k] not in (0, 1) for a in (first, second) for k in ("opening_half", "closing_half")) or pre_half > 1:
        return None
    between = elapsed(first["opening"], first["opening_half"], second["opening"], second["opening_half"])
    candidates = [
        phase for phase in range(3)
        if first["cycles"] == 35 + (phase != 0)
        and second["cycles"] == 35 + ((phase + between) % 3 != 0)
    ]
    if len(candidates) != 1:
        return None
    lead = 2 * signed_delta(pre, first["opening"]) + pre_half - first["opening_half"]
    return (candidates[0] + lead) % 3


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Incorrect #1512 packet size {len(raw)}")
    magic, version, ready, failed, completed, tv, address, end, *devices = HEADER.unpack_from(raw)
    if (magic, version, ready) != (0x43575231, 1, 1):
        raise ValueError("Missing completed #1512 packet header")
    if completed > MAX_LEGACY_ROWS or len(raw) != HEADER.size + max(LEGACY_ROWS, completed) * ROW.size:
        raise ValueError(f"Incorrect #1512 packet size {len(raw)} for {completed} completed rows")
    rows = []
    for visit, mode, read, slide, *words in ROW.iter_unpack(raw[HEADER.size:]):
        refs = [aperture(words[:6]), aperture(words[6:12])]
        pre, pre_next, written, restored = words[12:16]
        target = aperture(words[16:])
        target["opening_minus_written"] = signed_delta(target["opening"], written)
        half = delta(pre_next, pre)
        phase = launch_phase(*refs, pre, half)
        # The same Count origin extends to the target only in the NOP arm.
        if mode == 0 and phase is not None:
            lead = elapsed(pre, half, target["opening"], target["opening_half"])
            target["phase_from_reference"] = (phase + lead) % 3
        rows.append(dict(visit=visit, mode=mode, read=read, slide=slide, reference=refs,
                         pre=pre, pre_next=pre_next, pre_half=half, pre_phase=phase,
                         planned_count=written, restored=restored, target=target))
    return dict(packet_sha256=sha256(raw).hexdigest(), failed=failed, completed=completed, tv=tv,
                address=address, prime_end=end,
                before=dict(zip(DEVICE_FIELDS, devices[:14], strict=True)),
                after=dict(zip(DEVICE_FIELDS, devices[14:], strict=True)), rows=rows)


def decode_visibility(raw):
    magic, version, ready, failed, completed, tv, address, end, *devices = HEADER.unpack_from(raw)
    cases = VISIBILITY_MODES * len(GAPS) * SLIDES
    if ((magic, version, ready, tv, address) != (0x43575231, 2, 1, 1, 0xa0520000)
            or completed not in range(cases * VISIBILITY_VISITS + 1)
            or len(raw) != HEADER.size + completed * VISIBILITY_ROW.size):
        raise ValueError("Invalid #1512 visibility packet")
    rows = []
    for i, row in enumerate(VISIBILITY_ROW.iter_unpack(raw[HEADER.size:])):
        visit, mode, gap, slide, *words = row
        expected_visit, seq = divmod(i, cases)
        k = cases - 1 - seq if expected_visit & 1 else seq
        if (visit, mode, gap, slide) != (expected_visit, k % VISIBILITY_MODES,
                                        GAPS[k // (SLIDES * VISIBILITY_MODES)], k // VISIBILITY_MODES % SLIDES):
            raise ValueError(f"Invalid visibility visit {i}")
        before = [aperture(words[0:6]), aperture(words[6:12])]
        after = [aperture(words[12:18]), aperture(words[18:24])]
        pre, pre_next, written, first, following, settled, settled_next, restored = words[24:]
        pre_half, first_half, settled_half = delta(pre_next, pre), delta(following, first), delta(settled_next, settled)
        pre_phase = launch_phase(*before, pre, pre_half)
        settled_phase = launch_phase(*after, settled, settled_half)
        phase_span = None if pre_phase is None or settled_phase is None else (settled_phase - pre_phase) % 3
        if written != ((pre ^ 0x40000000) + max(mode - 1, 0)) & 0xffffffff:
            raise ValueError(f"Wrong generated seed at row {i}")
        origin = written if mode else pre
        rows.append(dict(visit=visit, mode=mode, gap=gap, slide=slide, before=before, after=after,
                         pre=pre, pre_next=pre_next, written=written, first=first, following=following,
                         settled=settled, settled_next=settled_next, restored=restored,
                         pre_half=pre_half, first_half=first_half if first_half < 2 else None,
                         settled_half=settled_half, pre_phase=pre_phase, settled_phase=settled_phase,
                         elapsed_mod3=phase_span, extra_clocks_mod3=None if phase_span is None else (phase_span - 16) % 3,
                         first_relative=signed_delta(first, origin), following_relative=signed_delta(following, origin),
                         settled_relative=signed_delta(settled, origin)))
    return dict(packet_sha256=sha256(raw).hexdigest(), version=version, failed=failed, completed=completed,
                tv=tv, address=address, prime_end=end,
                before=dict(zip(DEVICE_FIELDS, devices[:14], strict=True)),
                after=dict(zip(DEVICE_FIELDS, devices[14:], strict=True)), rows=rows)


def visibility_cohorts(rows):
    cohorts = defaultdict(Counter)
    for r in rows:
        key = (r["gap"], r["mode"], r["pre_phase"], r["pre_half"])
        labels = (r["first_relative"], r["following_relative"], r["settled_relative"],
                  r["first_half"], r["settled_half"], r["elapsed_mod3"])
        cohorts[key][labels] += 1
    return [dict(gap=key[0], mode=MODE_NAMES[key[1]], pre_phase=key[2], pre_half=key[3],
                 outcomes=[dict(first=a, following=b, settled=c, first_half=d, settled_half=e,
                                elapsed_mod3=f, visits=n) for (a, b, c, d, e, f), n in distribution.items()])
            for key, distribution in cohorts.items()]


def verify(data):
    issues = []
    if ((data["failed"], data["tv"], data["address"]) != (0, 1, 0xa0520000)
            or not LEGACY_ROWS <= data["completed"] <= MAX_LEGACY_ROWS):
        issues.append(f"Guest status {data['failed']:x}, completed {data['completed']}")
        return issues
    last = (VISITS - 1, CASES - 1)
    for index, r in enumerate(data["rows"]):
        visit, mode, read, slide = (r[key] for key in ("visit", "mode", "read", "slide"))
        if mode >= MODES or read >= READS or slide >= SLIDES:
            issues.append(f"Row {index}: invalid read, mode or slide")
            continue
        k = (read * SLIDES + slide) * MODES + mode
        position = (visit, CASES - 1 - k if visit & 1 else k)
        if index < LEGACY_ROWS and position != divmod(index, CASES):
            issues.append(f"Row {index}: wrong reciprocal traversal")
        if index >= LEGACY_ROWS:
            if position <= last or visit > last[0] + 1:
                issues.append(f"Row {index}: wrong reciprocal reacquisition traversal")
            last = position
        t = r["target"]
        if (t["second"] != (WORD if read == 2 else NEXT if read == 3 else 0)
                or any(a["word"] != WORD for a in [*r["reference"], t])):
            issues.append(f"Row {index}: returned data")
        offset = (mode - 1) % 3 if mode else 0
        expected = ((0xfffffff0 if mode >= 4 else r["pre"] + 3) + offset) & 0xffffffff
        if r["planned_count"] != expected or (mode >= 4 and not t["rollover"]):
            issues.append(f"Row {index}: Count intervention or rollover")
    return issues


def measurements(data):
    cohorts = defaultdict(list)
    for row in data["rows"]:
        if row["pre_phase"] is not None:
            cohorts[row["read"], row["pre_phase"], row["pre_half"], row["mode"]].append(row)
    result = []
    for (read, phase, half, mode), rows in sorted(cohorts.items()):
        times = Counter(r["target"]["cycles"] for r in rows)
        controls = {}
        for control in (0, 1):
            base = cohorts.get((read, phase, half, control), ())
            controls[f"signed_minimum_vs_{MODE_NAMES[control]}"] = (
                min(times) - min(r["target"]["cycles"] for r in base) if base else None)
        result.append(dict(read=READ_NAMES[read], pre_phase=phase, pre_half=half, mode=MODE_NAMES[mode],
                           cycles=dict(sorted(times.items())), minimum=min(times), **controls,
                           labels=sorted({r["target"]["count_label_residue"] for r in rows}),
                           opening_minus_written=sorted({r["target"]["opening_minus_written"] for r in rows}),
                           opening_halves=sorted({r["target"]["opening_half"] for r in rows}),
                           no_write_open_phases=sorted({r["target"]["phase_from_reference"] for r in rows
                                                        if "phase_from_reference" in r["target"]})))
    return result


def verify_timing(cohorts):
    """Grade the recurring short/long classes separately from retained tails."""
    issues = []
    if len(cohorts) != READS * 3 * 2 * MODES:
        issues.append(f"{len(cohorts)}/168 phase/half/mode cohorts")
    wrap_labels = defaultdict(set)
    for c in cohorts:
        mode, phase, half = c["mode"], c["pre_phase"], c["pre_half"]
        no_write = mode == "no_write"
        expected = SHORT[READ_NAMES.index(c["read"])] + (phase != (0 if no_write else 2))
        label = f"{c['read']}/{mode}/pre-phase {phase}/half {half}"
        if c["minimum"] != expected:
            issues.append(f"{label}: minimum {c['minimum']}, expected {expected}")
        if (c["opening_halves"] != [half if no_write else 0]
                or no_write and c["no_write_open_phases"] != [phase]):
            issues.append(f"{label}: opening phase or Count half")
        if not no_write and c["opening_minus_written"] != [5]:
            issues.append(f"{label}: MTC0 Count opening label {c['opening_minus_written']}, expected [5]")
        if mode.startswith("wrap_"):
            wrap_labels[c["read"], phase, half].update(c["labels"])
    for key, labels in wrap_labels.items():
        if labels != {0, 1, 2}:
            issues.append(f"{key}: rollover labels did not span all residues")
    return issues


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    raw = args.packet.read_bytes()
    if len(raw) >= HEADER.size and struct.unpack_from(">I", raw, 4)[0] == 2:
        report = decode_visibility(raw)
        report["cohorts"] = visibility_cohorts(report["rows"])
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        anchored = sum(r["elapsed_mod3"] is not None for r in report["rows"])
        print(f"{report['completed']} visibility visits, {anchored} with usable pre and post phase, "
              f"guest score {report['failed']:#x}")
        return bool(report["failed"])
    report = decode(raw)
    report["issues"] = verify(report)
    report["cohorts"] = [] if report["issues"] else measurements(report)
    report["timing_issues"] = [] if report["issues"] else verify_timing(report["cohorts"])
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    for issue in report["issues"]:
        print(issue)
    for issue in report["timing_issues"]:
        print(f"Timing observation: {issue}")
    anchored = sum(r["pre_phase"] is not None for r in report["rows"][:report["completed"]])
    print(f"{report['completed']} rows, {anchored} phase-resolved, {len(report['cohorts'])}/168 cohorts")
    return bool(report["failed"])


if __name__ == "__main__":
    raise SystemExit(main())
