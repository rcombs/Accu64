#!/usr/bin/env python3
"""Decode a single 320-byte SP refill across staged CPU D-cache evictions."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_sp_cache_conflict import bracket, delta, difference

HEADER, ROW = struct.Struct(">16I"), struct.Struct(">282I")
VISITS, STAGES, WORDS, WORDS_PER_LINE = 2, 6, 80, 4
PHASES = (0, 16, 32, 40, 48, 56, 64, 72, 80, 88, 96, 112, 128, 160, 192, 256)
MODES = ("no_conflict", "overlap", "published")
OLD, NEW, ALIAS = 0x27c50040, 0xd9120050, 0x83154000
SP, ISSUED, DRAINED = 1, 0x80, 0x100


def pattern(payload):
    """Classify each word independently to preserve a torn 16-byte line."""
    return "".join("O" if word == OLD + i else "N" if word == NEW + i else "?"
                   for i, word in enumerate(payload))


def decode_trial(w, modes=MODES):
    visit, phase, delay, mode, errors = w[:5]
    release = list(w[5:7])
    loads = [list(w[i:i + 2]) for i in range(7, 19, 2)]
    issue, drain, raw, ack = (list(w[i:i + 2]) for i in (20, 22, 24, 26))
    first_status, status, mi, ack_mi, pc = w[28:33]
    sampled_signals = dict(issue=issue, drain=drain)
    # STATUS precedes MI in a poll. A flag can appear between those
    # reads, and both RSP strobes precede the BREAK that raises MI.SP.
    if mi & SP:
        if not issue[1] and status & ISSUED:
            issue = raw
        if not drain[1] and status & DRAINED:
            drain = raw
    busy_first, busy_reads = w[33:35]
    rsp_cursors, cpu_cursors, guards = list(w[35:38]), list(w[38:41]), w[41]
    old, final, payload = [list(w[i:i + WORDS]) for i in (42, 122, 202)]
    marks = pattern(payload)
    return dict(visit=visit, phase=phase, delay_iterations=delay, mode=modes[mode], errors=errors,
                release=release, loads=loads, loaded_xor=w[19], issue_signal=issue, drain_signal=drain,
                directly_sampled_signals=sampled_signals,
                raw_sp=raw, ack=ack, first_status=first_status, terminal_status=status, raw_mi=mi,
                after_ack=ack_mi, pc=pc, busy_first=busy_first, busy_reads=busy_reads,
                rsp_cursors=rsp_cursors, cpu_cursors=cpu_cursors, guard_errors=guards,
                backing_before=old, backing_after=final, copied=payload,
                line_pattern=[marks[i:i + WORDS_PER_LINE] for i in range(0, WORDS, WORDS_PER_LINE)],
                release_to_issue_signal=difference(issue, release), release_to_drain_signal=difference(drain, release),
                release_to_raw_sp=difference(raw, release), issue_signal_to_drain_signal=difference(drain, issue),
                issue_signal_minus_load=[difference(issue, pair) for pair in loads],
                drain_signal_minus_load=[difference(drain, pair) for pair in loads],
                load_from_release=[difference(pair, release) for pair in loads],
                load_duration=[delta(hi, lo) for lo, hi in loads],
                cpu_burst_duration=difference(loads[-1], loads[0]))


def issues(row, source, local, break_pc):
    problems = []
    if row["errors"] or row["guard_errors"]:
        problems.append(f"guest errors {row['errors']:#x}, guards {row['guard_errors']}")
    release, issue, drain, raw, ack = (row[k] for k in ("release", "issue_signal", "drain_signal", "raw_sp", "ack"))
    loads = row["loads"]
    if (not all(map(bracket, (release, issue, drain, raw, ack, *loads)))
            or delta(loads[0][0], release[1]) < 176
            or any(delta(b[0], a[1]) < 0 for a, b in zip(loads, loads[1:]))
            or delta(issue[1], release[0]) < 0 or delta(drain[1], issue[0]) < 0
            or delta(raw[1], drain[0]) < 0 or delta(ack[0], raw[1]) < 0
            or not row["raw_mi"] & SP or row["after_ack"] & SP
            or not issue[1] or not drain[1]):
        problems.append("release, load, signal or raw IRQ ordering")
    if (row["terminal_status"] & 0x1cf != 0x1c3 or row["pc"] & 0xffc != break_pc
            or row["busy_first"] not in (0, 1) or row["busy_first"] != bool(row["busy_reads"])):
        problems.append("RSP terminal status, BREAK or BUSY witness")
    end = [local + WORDS * 4, source + WORDS * 4, 0xff8]
    if row["rsp_cursors"] != end or row["cpu_cursors"] != end:
        problems.append("terminal DMA cursors")
    if row["loaded_xor"] != 4:
        problems.append("CPU loaded tags")

    mode = row["mode"]
    before = "N" * WORDS if mode == "published" else "O" * WORDS
    partial = STAGES * WORDS_PER_LINE
    after = "N" * partial + "O" * (WORDS - partial) if mode == "overlap" else before
    if pattern(row["backing_before"]) != before or pattern(row["backing_after"]) != after:
        problems.append("backing before or after the timed evictions")
    observed = "".join(row["line_pattern"])
    if mode == "overlap":
        if "?" in observed or any(x != "O" for x in observed[partial:]):
            problems.append("DMA data outside the staged publication")
    elif observed != before:
        problems.append("no-conflict or fully published DMA payload")
    return problems


def decode(data):
    if len(data) != HEADER.size + VISITS * len(PHASES) * len(MODES) * ROW.size:
        raise ValueError(f"Unexpected SP cache refill packet size {len(data)}")
    (magic, version, ready, error, complete, source, conflict, control, local, stages, phases, visits,
     modes, words, break_pc, tv) = HEADER.unpack_from(data)
    if (magic, version, ready, local, stages, phases, visits, modes, words, tv) != (
            0x53524631, 1, 1, 0x380, STAGES, len(PHASES), VISITS, len(MODES), WORDS, 1):
        raise ValueError("Invalid SP cache refill header")
    if source & 8191 or (conflict, control) != (source + 8192, source + 8704):
        raise ValueError("Unexpected cache-index geometry")
    failures = []
    if error or complete != VISITS * len(PHASES) * len(MODES):
        failures.append(f"guest setup {error:#x}, {complete} trials completed")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, phase_mode = divmod(index, len(PHASES) * len(MODES))
        phase, mode = divmod(phase_mode, len(MODES))
        actual = w[:4]
        if actual != (visit, phase, PHASES[phase], mode):
            failures.append(f"{visit}/{PHASES[phase]}/{MODES[mode]}: missing or mislabeled trial")
            continue
        row = decode_trial(w)
        rows.append(row)
        problems = issues(row, source, local, break_pc)
        failures.extend(f"{visit}/{PHASES[phase]}/{MODES[mode]}: {problem}" for problem in problems)
    timings = []
    if len(rows) == VISITS * len(PHASES) * len(MODES):
        for i in range(0, len(rows), len(MODES)):
            control_row, observed, published = rows[i:i + len(MODES)]
            timings.append(dict(visit=observed["visit"], phase=observed["phase"],
                                delay_iterations=observed["delay_iterations"],
                                line_pattern=observed["line_pattern"],
                                no_conflict_busy_reads=control_row["busy_reads"],
                                overlap_busy_reads=observed["busy_reads"], published_busy_reads=published["busy_reads"],
                                overlap_minus_no_conflict={
                                    k: difference(observed[k], control_row[k]) for k in (
                                        "release_to_issue_signal", "release_to_drain_signal",
                                        "release_to_raw_sp", "cpu_burst_duration")},
                                published_minus_no_conflict_raw_sp=difference(
                                    published["release_to_raw_sp"], control_row["release_to_raw_sp"])))
    return dict(sha256=sha256(data).hexdigest(), source=source, conflict=conflict, control=control,
                local=local, complete=complete, break_pc=break_pc, issues=failures, rows=rows, paired=timings)


def sweep_issues(report):
    """Check the coarse console ordering while allowing interior phase variation."""
    problems = []
    for visit in range(VISITS):
        rows = [r for r in report["paired"] if r["visit"] == visit]
        partial = False
        for row in rows:
            delay = row["delay_iterations"]
            staged = "".join(row["line_pattern"][:STAGES])
            if delay <= 32 and "N" in staged:
                problems.append(f"visit {visit} delay {delay}: early refill observes a staged writeback")
            if delay >= 160 and "O" in staged:
                problems.append(f"visit {visit} delay {delay}: late refill misses a staged writeback")
            if 32 < delay < 160:
                partial |= "N" in staged and "O" in staged
        if not partial:
            problems.append(f"visit {visit}: no mixed refill across the staged lines")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check-sweep", action="store_true", help="verify the qualified early, mixed, and late ordering")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.check_sweep and not result["issues"]:
            result["issues"] += sweep_issues(result)
        if args.json:
            args.json.write_text(json.dumps(result, indent=2) + "\n")
        print(f"{result['complete']} completed trials, {len(result['issues'])} differences")
        for issue in result["issues"]:
            print(issue)
        return bool(result["issues"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
