#!/usr/bin/env python3
"""Decode Accu64 #1361 packets and compare writeback timing captures."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">8I")
ROW = struct.Struct(">39I")
PHASE_OFFSETS = (-24, -12, 0, 12, 24)
PHASE_ROWS_PER_OFFSET = 16
PHASE_ROWS = 4 * len(PHASE_OFFSETS) * PHASE_ROWS_PER_OFFSET
ROWS = {1: 160, 2: 160, 3: 160, 4: 400, 5: PHASE_ROWS}
TIMING_FAILURE = 0x100
PAIR_PHASE_FAILURE = 0x80
TIMES = (
    "edge_before", "edge_after", "line_before", "line_after",
    "issue_begin", "issue_end", "order_begin", "order_end", "sync_end",
    "value", "line_end", "prime_errors", "writeback_errors", "invalid_errors",
)
DEVICES = ("sp", "dp", "mi", "ai", "length", "pi", "si", "vi", "horizontal")
METRICS = ("issue", "dwell", "ordered", "through_order", "final_sync")


def diff(after, before):
    return ((after - before + 2**31) % 2**32) - 2**31


def decode(path):
    packet = path.read_bytes()
    if len(packet) < HEADER.size:
        raise ValueError(f"{path}: incorrect transcript size")
    magic, version, count, failures, target, distinct, code, origin = HEADER.unpack_from(packet)
    if magic != 0x49585331 or version not in ROWS or count > ROWS[version]:
        raise ValueError(f"{path}: invalid header")
    rows = ROWS[version]
    if len(packet) != HEADER.size + rows * ROW.size:
        raise ValueError(f"{path}: incorrect transcript size")
    samples = []
    for i in range(count):
        fields = ROW.unpack_from(packet, HEADER.size + i * ROW.size)
        sequence, visible, spacing, burst, read, dirty, errors = fields[:7]
        visit = i // (rows // 2)
        phase = 0
        if version == 5:
            order = i % (PHASE_ROWS // 2) // PHASE_ROWS_PER_OFFSET % len(PHASE_OFFSETS)
            phase = PHASE_OFFSETS[order if visit == 0 else len(PHASE_OFFSETS) - 1 - order]
        t = dict(zip(TIMES, fields[7:21]))
        if version >= 3:
            t["line_at_arm"] = t.pop("line_before")
            t["line_after_order"] = t.pop("line_after")
        before = dict(zip(DEVICES, fields[21:30]))
        after = dict(zip(DEVICES, fields[30:]))
        issue_age = [diff(t["issue_begin"], t[k]) for k in ("edge_after", "edge_before")]
        order_age = [diff(t["order_begin"], t[k]) for k in ("edge_after", "edge_before")]
        timing = dict(
            issue=diff(t["issue_end"], t["issue_begin"]),
            dwell=diff(t["order_begin"], t["issue_end"]),
            ordered=diff(t["order_end"], t["order_begin"]),
            through_order=diff(t["order_end"], t["issue_begin"]),
            final_sync=diff(t["sync_end"], t["order_end"]),
        )
        # Timing disagreements remain available for signed emulator comparisons.
        # The pair-phase flag applies to both phases and is attached to the second row.
        measured = not errors & ~(TIMING_FAILURE | PAIR_PHASE_FAILURE | 0x28)
        issue_valid = measured and not errors & (PAIR_PHASE_FAILURE | 0x08)
        order_valid = measured and not errors & (PAIR_PHASE_FAILURE | 0x20)
        samples.append(dict(sequence=sequence, visit=visit, visible=bool(visible), spacing_clocks=spacing,
                            burst_lines=burst, ordered_read=bool(read), dirty=bool(dirty), errors=errors,
                            phase_offset=phase, issue_age=issue_age, order_age=order_age,
                            ip2_edge=[t["edge_before"], t["edge_after"]] if version >= 3 else None,
                            raw=t, before=before, after=after,
                            timing=timing, valid=issue_valid and order_valid,
                            issue_valid=issue_valid, order_valid=order_valid))
    return dict(path=str(path), version=version, failures=failures, complete=count == rows,
                addresses=dict(target=target, distinct=distinct, code=code, origin=origin),
                samples=samples)


def intersection(samples, name):
    lo = max(s[name][0] for s in samples)
    hi = min(s[name][1] for s in samples)
    return [lo, hi] if lo <= hi else None


def contrast(terms):
    witnesses = [sample for sample, _ in terms]
    issue = intersection(witnesses, "issue_age")
    order = intersection(witnesses, "order_age")
    return dict(sequences=[s["sequence"] for s in witnesses], issue_age=issue, order_age=order,
                matched=bool(issue and order and all(s["valid"] for s in witnesses)),
                issue_matched=bool(issue and all(s["issue_valid"] for s in witnesses)),
                order_matched=bool(order and all(s["order_valid"] for s in witnesses)),
                signed={m: sum(s["timing"][m] * sign for s, sign in terms) for m in METRICS})


def comparisons(samples):
    index = {(s["visit"], s["phase_offset"], s["visible"], s["burst_lines"], s["ordered_read"],
              s["spacing_clocks"], s["dirty"]): s for s in samples}
    pairs, spacing, read_vs_sync, extra_line = [], [], [], []
    for key, dirty in index.items():
        visit, phase, visible, burst, read, gap, is_dirty = key
        fields = dict(visit=visit, phase_offset=phase, visible=visible, burst_lines=burst,
                      ordered_read=read, spacing_clocks=gap)
        if not is_dirty or (*key[:-1], False) not in index:
            continue
        clean = index[(*key[:-1], False)]
        terms = [(dirty, 1), (clean, -1)]
        pairs.append(fields | contrast(terms))
        previous = (visit, phase, visible, burst - 1, read, gap)
        if burst <= 4 and (*previous, True) in index and (*previous, False) in index:
            extra_line.append(fields | contrast(terms + [(index[(*previous, True)], -1), (index[(*previous, False)], 1)]))
        zero = (visit, phase, visible, burst, read, 0)
        if gap and (*zero, True) in index and (*zero, False) in index:
            spacing.append(fields | contrast(terms + [(index[(*zero, True)], -1), (index[(*zero, False)], 1)]))
        sync = (visit, phase, visible, burst, False, gap)
        if read and (*sync, True) in index and (*sync, False) in index:
            read_vs_sync.append(fields | contrast(terms + [(index[(*sync, True)], -1), (index[(*sync, False)], 1)]))
    return dict(dirty_minus_clean=pairs, extra_dirty_line=extra_line, spacing_minus_zero=spacing,
                distinct_read_minus_sync=read_vs_sync)


def phase_comparisons(pairs):
    dimensions = ("visit", "burst_lines", "ordered_read", "spacing_clocks")
    index = {(tuple(p[k] for k in dimensions), p["phase_offset"], p["visible"]): p for p in pairs}

    def delta(pair, control):
        return dict(sequences=pair["sequences"], control_sequences=control["sequences"],
                    issue_age=pair["issue_age"], control_issue_age=control["issue_age"],
                    order_age=pair["order_age"], control_order_age=control["order_age"],
                    signed={m: pair["signed"][m] - control["signed"][m] for m in METRICS})

    phase_minus_nominal, visible_minus_blank = [], []
    for (key, phase, visible), pair in index.items():
        fields = dict(zip(dimensions, key, strict=True)) | dict(phase_offset=phase, visible=visible)
        if phase and (control := index.get((key, 0, visible))):
            phase_minus_nominal.append(fields | delta(pair, control) |
                                       dict(matched=pair["matched"] and control["matched"]))
        if visible and (control := index.get((key, phase, False))):
            visible_minus_blank.append(fields | delta(pair, control) |
                                       dict(matched=pair["matched"] and control["matched"] and
                                            intersection([pair, control], "issue_age") is not None and
                                            intersection([pair, control], "order_age") is not None))
    return dict(phase_minus_nominal=phase_minus_nominal, visible_minus_blank=visible_minus_blank)


def reference_errors(candidates, references):
    """Compare to every valid physical interval that overlaps both timing anchors."""
    dimensions = ("phase_offset", "visible", "burst_lines", "ordered_read", "spacing_clocks")
    matches = []
    for candidate in candidates:
        key = tuple(candidate[d] for d in dimensions)
        physical = [r for r in references if r["matched"] and candidate["matched"]
                    and tuple(r[d] for d in dimensions) == key
                    and intersection([candidate, r], "issue_age") and intersection([candidate, r], "order_age")]
        if physical:
            residual = {}
            for metric in METRICS:
                errors = [candidate["signed"][metric] - r["signed"][metric] for r in physical]
                residual[metric] = [min(errors), max(errors)]
            matches.append(dict(candidate=candidate["sequences"], physical=len(physical),
                                signed_candidate_minus_physical=residual))
    return matches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    out = decode(args.packet)
    out.update(comparisons(out["samples"]))
    if out["version"] == 5:
        out.update(phase_comparisons(out["dirty_minus_clean"]))
    if args.reference:
        references = []
        for p in args.reference:
            physical = decode(p)
            references.extend(comparisons(physical["samples"])["dirty_minus_clean"])
        out["signed_against_reference"] = reference_errors(out["dirty_minus_clean"], references)
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
