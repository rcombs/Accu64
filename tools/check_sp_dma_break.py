#!/usr/bin/env python3
"""Decode CPU observations of short incoming DMA and RSP BREAK (#1508, #1526)."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">31I")
ROW = struct.Struct(">28I")
WIDTH_GROUP = struct.Struct(">32I")
PROGRAMS = ("dma-break", "dma-store-break", "dry-break")
TAPS = ("status", "busy", "mi", "dmem", "pc", "first-broke", "first-irq")
SLIDES = (0, 4, 8, 12, 16, 24, 32, 48, 64, 96)
PHASES = 6
SINGLE_TAPS = 5
CUTS = len(SLIDES) * SINGLE_TAPS
POINTS = CUTS + 2
VISIT_ROWS = len(PROGRAMS) * PHASES * POINTS
COMPACT_SLIDES = (16, 32, 48)
COMPACT_POINTS = len(COMPACT_SLIDES) + 2
COMPACT_ROWS = len(PROGRAMS) * PHASES * COMPACT_POINTS
WIDTHS = (0, 320, 320, 0)
WIDTH_SLIDES = (0, *range(8, 26), 32, 40, 48, 96)
WIDTH_CUTS = 2 * len(WIDTH_SLIDES)
WIDTH_POINTS = WIDTH_CUTS + 2
WIDTH_ROWS = 2 * PHASES * WIDTH_POINTS
VI_FIELDS = ("control", "origin", "width", "intr", "beam", "burst", "v_sync", "h_sync", "leap",
             "h_start", "v_start", "v_burst", "x_scale", "y_scale")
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
    if len(raw) < HEADER.size:
        raise ValueError("Truncated BREAK header")
    h = HEADER.unpack_from(raw)
    magic, version, ready, completed, planned, failed, source, local, offer_pc, stop_pc, store_stop_pc = h[:11]
    boundary = (magic, version) == (0x53444232, 2)
    compact = (magic, version) == (0x53444233, 3)
    groups = []
    row_offset = HEADER.size + (len(WIDTHS) * WIDTH_GROUP.size if boundary else 0)
    visit_rows = COMPACT_ROWS if compact else VISIT_ROWS
    expected = len(WIDTHS) * WIDTH_ROWS if boundary else 2 * visit_rows
    if (not (boundary or compact) and (magic, version) != (0x53444231, 1)) or ready != 1 or planned != expected or completed > planned:
        raise ValueError("Invalid BREAK header")
    if len(raw) != row_offset + planned * ROW.size:
        raise ValueError("Invalid BREAK packet size")
    if boundary:
        seen = 0
        for group, nominal_width in enumerate(WIDTHS):
            width, visit, n, errors, *vi = WIDTH_GROUP.unpack_from(raw, HEADER.size + group * WIDTH_GROUP.size)
            if (seen < completed and ((width, visit) != (nominal_width, group // 2) or not 0 < n <= WIDTH_ROWS)
                    or seen >= completed and (n or errors)):
                raise ValueError(f"Unexpected width group at index {group}")
            seen += n
            groups.append(dict(width=nominal_width, visit=group // 2, completed=n, failed=errors,
                               vi_before=dict(zip(VI_FIELDS, vi[:14])), vi_after=dict(zip(VI_FIELDS, vi[14:]))))
        if seen != completed:
            raise ValueError("Width groups disagree with visit count")
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[row_offset:])):
        if i >= completed:
            break
        (visit, program, observer, phase, gap, errors, early, release_lo, release_hi,
         read_lo, read_hi, next_count, value, prior_lo, prior_hi,
         status, busy, pc, mi, mem, dram, rd_len, wr_len, word0, word1, marker, guard, ack) = values
        if boundary:
            group, n = divmod(i, WIDTH_ROWS)
            expected_visit = group // 2
            arm = WIDTH_ROWS - 1 - n if expected_visit else n
            point = arm // PHASES % WIDTH_POINTS
            expected_program = arm // (PHASES * WIDTH_POINTS)
            expected_tap = (2 if point & 1 else 0) if point < WIDTH_CUTS else SINGLE_TAPS + point - WIDTH_CUTS
            expected_slide = WIDTH_SLIDES[point // 2] if point < WIDTH_CUTS else 0
        else:
            expected_visit = i // visit_rows
            arm = min(i, planned - 1 - i)
            points = COMPACT_POINTS if compact else POINTS
            taps = 1 if compact else SINGLE_TAPS
            slides = COMPACT_SLIDES if compact else SLIDES
            cuts = len(slides) * taps
            point = arm // PHASES % points
            expected_program = arm // (PHASES * points)
            expected_tap = point % taps if point < cuts else SINGLE_TAPS + point - cuts
            expected_slide = slides[point // taps] if point < cuts else 0
        if (visit, program, observer, phase, gap) != (
            expected_visit, expected_program, expected_tap, arm % PHASES, expected_slide
        ):
            raise ValueError(f"Unexpected BREAK experiment at row {i}")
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
        if boundary:
            rows[-1]["vi_width"] = WIDTHS[group]
    report = dict(sha256=sha256(raw).hexdigest(), completed=completed, planned=planned, failed=failed,
                source=source, local=local, offer_pc=offer_pc, break_pcs=[stop_pc, store_stop_pc],
                before=dict(zip(DEVICE_FIELDS, h[11:21])), after=dict(zip(DEVICE_FIELDS, h[21:31])), rows=rows)
    if boundary:
        report["width_groups"] = groups
    return report


def width_key(row):
    return (row["vi_width"],) if "vi_width" in row else ()


def cohort(row):
    return (row["visit"], row["program"], row["phase"]) + width_key(row)


def launch_cohort(row):
    return (row["visit"], row["program"], row["launch_label"]) + width_key(row)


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
        axis = (r["program"], r["tap"], r["slide"]) + width_key(r)
        counts.setdefault(axis, Counter())[f'{r["value"]:08x}'] += 1
        if r["tap"] in TAPS[:SINGLE_TAPS]:
            # These brackets come from distinct launches. A DMEM read
            # can stall until transfer completion on the bus.
            for event in ("first-broke", "first-irq"):
                if peer := events.get(launch_cohort(r) + (event,)):
                    r[f"relative_to_{event}"] = subtract(r["sample_aperture"], peer["edge"])
    return [dict(program=p, tap=t, slide=g, values=dict(c), **({"vi_width": width[0]} if width else {}))
            for (p, t, g, *width), c in sorted(counts.items())]


def compare(row, other):
    return dict(arm=key(row), reference_arm=key(other), value=row["value"], reference_value=other["value"],
                failed=[row["failed"], other["failed"]],
                read_intersection=intersect(row["sample_aperture"], other["sample_aperture"]),
                launch_labels=[row["launch_label"], other["launch_label"]],
                signed_latency=row["latency"] - other["latency"],
                signed_aperture=subtract(row["sample_aperture"], other["sample_aperture"]),
                signed_edge=subtract(row["edge"], other["edge"]) if row["edge"] and other["edge"] else None)


def compare_widths(report):
    """Pair 320-minus-zero intervals by measured CPU launch label."""
    def coordinates(row):
        return tuple(row[k] for k in ("visit", "program", "launch_label", "tap", "slide"))

    eligible = [r for r in report["rows"] if not r["failed"] and r["launch_label"] is not None]
    zero = {coordinates(r): r for r in eligible if r["vi_width"] == 0}
    return [compare(r, zero[coordinates(r)]) for r in eligible
            if r["vi_width"] == 320 and coordinates(r) in zero]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["summary"] = analyze(report)
    if "width_groups" in report:
        report["width_320_minus_zero"] = compare_widths(report)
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
