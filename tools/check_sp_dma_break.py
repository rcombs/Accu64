#!/usr/bin/env python3
"""Decode #1508 CPU observations of a short incoming DMA and RSP BREAK."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">31I")
ROW = struct.Struct(">28I")
PROGRAMS = ("dma-break", "dma-store-break", "dry-break")
TAPS = ("status", "busy", "mi", "dmem", "pc", "first-broke", "first-irq")
SLIDES = (0, 4, 8, 12, 16, 24, 32, 48, 64, 96)
PHASES = 6
SINGLE_TAPS = 5
CUTS = len(SLIDES) * SINGLE_TAPS
POINTS = CUTS + 2
VISIT_ROWS = len(PROGRAMS) * PHASES * POINTS
DEVICE_FIELDS = ("vi_control", "h_start", "v_start", "beam", "ai_len", "ai_status", "dpc", "pi", "si", "mi")


def delta(end, start):
    return (end - start) & 0xffffffff


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def relative(lo, hi, release_lo, release_hi):
    # A lower bracket may precede release_hi by one tick.
    lower = delta(lo, release_hi)
    return [lower if lower < 0x80000000 else lower - 0x100000000, delta(hi, release_lo)]


def decode(raw):
    if len(raw) != HEADER.size + 2 * VISIT_ROWS * ROW.size:
        raise ValueError("Invalid SDB1 size")
    h = HEADER.unpack_from(raw)
    magic, version, ready, completed, planned, failed, source, local, offer_pc, stop_pc, store_stop_pc = h[:11]
    if (magic, version, ready, planned) != (0x53444231, 1, 1, 2 * VISIT_ROWS) or completed > planned:
        raise ValueError("Invalid SDB1 header")
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i >= completed:
            break
        (visit, program, observer, phase, gap, errors, early, release_lo, release_hi,
         read_lo, read_hi, next_count, value, prior_lo, prior_hi,
         status, busy, pc, mi, mem, dram, rd_len, wr_len, word0, word1, marker, guard, ack) = values
        arm = min(i, planned - 1 - i)
        point = arm // PHASES % POINTS
        expected_tap = point % SINGLE_TAPS if point < CUTS else SINGLE_TAPS + point - CUTS
        expected_slide = SLIDES[point // SINGLE_TAPS] if point < CUTS else 0
        if (visit, program, observer, phase, gap) != (
            i // VISIT_ROWS, arm // (PHASES * POINTS), expected_tap, arm % PHASES, expected_slide
        ):
            raise ValueError(f"Unexpected SDB1 experiment at row {i}")
        open_half = 3 - delta(release_lo, early)
        close_half = delta(next_count, read_hi)
        sampled = any((early, release_lo, release_hi, read_lo, read_hi, next_count))
        key_half = open_half if sampled and open_half in (0, 1) else None
        edge = (relative(prior_lo or release_lo, read_hi, release_lo, release_hi)
                if sampled and observer >= SINGLE_TAPS else None)
        rows.append(dict(visit=visit, program=PROGRAMS[program], tap=TAPS[observer], phase=phase,
                         slide=gap, failed=errors, value=value, release=[release_lo, release_hi],
                         read=[read_lo, read_hi], early=early, next=next_count,
                         prior=[prior_lo, prior_hi] if prior_lo or prior_hi else None,
                         release_open_half=key_half, read_close_half=close_half if close_half <= 1 and sampled else None,
                         launch_label=(2 * release_lo + key_half + 1) % PHASES if key_half is not None else None,
                         sample_aperture=relative(read_lo, read_hi, release_lo, release_hi) if sampled else None,
                         latency=delta(read_hi, read_lo) if sampled else None, edge=edge,
                         settled=dict(status=status, busy=busy, pc=pc, mi=mi, mem=mem, dram=dram,
                                      rd_len=rd_len, wr_len=wr_len, data=[word0, word1], marker=marker,
                                      guards=guard, ack_mi=ack)))
    return dict(sha256=sha256(raw).hexdigest(), completed=completed, planned=planned, failed=failed,
                source=source, local=local, offer_pc=offer_pc, break_pcs=[stop_pc, store_stop_pc],
                before=dict(zip(DEVICE_FIELDS, h[11:21])), after=dict(zip(DEVICE_FIELDS, h[21:31])), rows=rows)


def cohort(row):
    return row["visit"], row["program"], row["phase"]


def launch_cohort(row):
    return row["visit"], row["program"], row["launch_label"]


def key(row):
    return cohort(row) + (row["tap"], row["slide"])


def phase_key(row):
    return launch_cohort(row) + (row["tap"], row["slide"])


def intersect(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def analyze(report):
    rows = [r for r in report["rows"] if r["sample_aperture"] is not None]
    events = {launch_cohort(r) + (r["tap"],): r for r in rows
              if r["edge"] is not None and r["launch_label"] is not None}
    counts = {}
    for r in rows:
        axis = (r["program"], r["tap"], r["slide"])
        counts.setdefault(axis, Counter())[f'{r["value"]:08x}'] += 1
        if r["tap"] in TAPS[:SINGLE_TAPS]:
            # These brackets come from distinct launches. A DMEM read
            # can stall until transfer completion on the bus.
            for event in ("first-broke", "first-irq"):
                if peer := events.get(launch_cohort(r) + (event,)):
                    r[f"relative_to_{event}"] = subtract(r["sample_aperture"], peer["edge"])
    return [dict(program=p, tap=t, slide=g, values=dict(c))
            for (p, t, g), c in sorted(counts.items())]


def compare(row, other):
    return dict(arm=key(row), reference_arm=key(other), value=row["value"], reference_value=other["value"],
                failed=[row["failed"], other["failed"]],
                read_intersection=intersect(row["sample_aperture"], other["sample_aperture"]),
                launch_labels=[row["launch_label"], other["launch_label"]],
                signed_latency=row["latency"] - other["latency"],
                signed_aperture=subtract(row["sample_aperture"], other["sample_aperture"]),
                signed_edge=subtract(row["edge"], other["edge"]) if row["edge"] and other["edge"] else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["summary"] = analyze(report)
    report["references"] = {}
    for path in args.reference:
        peer = decode(path.read_bytes())
        observed = [r for r in peer["rows"] if r["sample_aperture"] is not None]
        requested = {key(r): r for r in observed}
        measured = {phase_key(r): r for r in observed if r["launch_label"] is not None}
        comparisons = {"requested_label": [], "measured_label": []}
        for row in report["rows"]:
            if row["sample_aperture"] is None:
                continue
            if other := requested.get(key(row)):
                comparisons["requested_label"].append(compare(row, other))
            if other := measured.get(phase_key(row)):
                comparisons["measured_label"].append(compare(row, other))
        report["references"][peer["sha256"]] = comparisons
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{report['planned']} visits, failures {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != report["planned"])


if __name__ == "__main__":
    raise SystemExit(main())
