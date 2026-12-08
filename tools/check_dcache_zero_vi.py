#!/usr/bin/env python3
"""Decode the cache zero-fill VI closure or first-pass aperture arms."""

import argparse
import json
from pathlib import Path
import struct

from check_dcache_index_vi import DEVICES, elapsed, quiet
from check_rdp_vi_fetch import VI_NAMES

MAGIC = 0x5a564931
FIRST8_MAGIC = 0x5a385631
FIRST8_CUTS = (8192, 16384, 24576)
FIRST8_GAPS = (0, 16, 48)
FIRST8_MARGIN = 64
VISITS, STORE_BYTES, GROUP_BYTES, LAUNCH, CLOSE = 4, 262144, 256, 384, 4
MODES = ("blank", "visible", "closing")
STATES = ("clean", "dirty")
CONTROL, H_VISIBLE = 0x13016, 0x006c02ec
OLD_FILL, OLD_VICTIM, VICTIM_TAG = 0x71946a1d, 0x28c6539b, 0x93af4705
HEADER = struct.Struct(">26I")
ROW = struct.Struct(">64I")
TOTAL = VISITS * len(MODES) * len(STATES)
SIZE = HEADER.size + TOTAL * ROW.size


def edge(words):
    lo, hi, first, second = words
    return dict(count=[lo, hi], vi_current=[first, second])


def decode_row(words):
    fields = ("failed", "mode", "dirty", "mode_line", "h_start", "guard_errors", "fill_errors",
              "victim_errors", "h_end", "control")
    work = words[36:]
    return dict(zip(fields, words[:10], strict=True),
                before=dict(zip(DEVICES, words[10:23], strict=True)),
                after=dict(zip(DEVICES, words[23:36], strict=True)),
                launch=edge(work[:4]), crossing=edge(work[5:9]), start=work[4],
                write=list(work[9:11]), cursor=work[11], h_readback=work[12], line_after=work[13],
                checkpoints=list(work[14:17]), end=work[17], sync=work[18],
                backing=list(work[19:22]), drain=list(work[22:25]),
                victim_backing=list(work[25:27]), next_h=work[27])


def decode(raw, *, magic=MAGIC):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    header = HEADER.unpack_from(raw)
    if header[:3] != (magic, 1, 1):
        raise ValueError("Missing completed zero-fill VI report")
    rows = iter(ROW.iter_unpack(raw[HEADER.size:]))
    return dict(failed=header[3], tv=header[4], complete=header[5], bytes=header[6],
                group=header[7], target=header[8], victim=header[9], screen=header[10],
                launch_line=header[11], vi=dict(zip(VI_NAMES, header[12:], strict=True)),
                visits=[{mode: {state: decode_row(next(rows)) for state in STATES}
                         for mode in MODES} for _ in range(VISITS)])


def functional(data, *, first8=False):
    errors = []
    if (data["tv"], data["complete"], data["bytes"], data["group"], data["launch_line"]) != (
            1, TOTAL, STORE_BYTES, GROUP_BYTES, LAUNCH) or data["failed"]:
        errors.append(f"Setup {data['failed']:#x}, {data['complete']}/{TOTAL} completed")
    vi = data["vi"]
    if (not data["target"] or not data["victim"] or (data["target"] | data["victim"]) & 8191
            or data["target"] <= data["victim"] < data["target"] + STORE_BYTES
            or (vi["control"], vi["origin"], vi["width"], vi["v_sync"], vi["h_sync"],
                vi["h_start"], vi["v_start"], vi["leap"]) !=
               (CONTROL, data["screen"], 320, 525, 3093, 0, 0x002501ff, 0x0c150c15)):
        errors.append("VI mode or cache alias geometry")
    for visit, modes in enumerate(data["visits"]):
        for m, (mode, states) in enumerate(modes.items()):
            for dirty, (state, r) in enumerate(states.items()):
                label = f"visit {visit} {mode}/{state}"
                start_h = 0 if mode == "blank" else H_VISIBLE
                end_h = H_VISIBLE if mode == "visible" else 0
                if (r["failed"] or (r["mode"], r["dirty"], r["control"]) != (m, dirty, CONTROL)
                        or (r["h_start"], r["h_end"], r["next_h"], r["h_readback"]) !=
                           (start_h, end_h, end_h, end_h)
                        or r["mode_line"] & 0x3fe != 522):
                    errors.append(f"{label}: setup or H_START readback flags {r['failed']:#x}")
                back = OLD_VICTIM if dirty else VICTIM_TAG
                if (r["fill_errors"] or r["victim_errors"] or r["guard_errors"]
                        or r["backing"] != [0, OLD_FILL, OLD_FILL] or r["victim_backing"] != [back, back]):
                    errors.append(f"{label}: cached victim, pending tail, final data or guard")
                if (not quiet(r["before"]) or not quiet(r["after"]) or
                        any(r["before"][k] != r["after"][k] for k in ("start", "end", "current"))):
                    errors.append(f"{label}: active peripheral")
                launch = [line & 0x3fe for line in r["launch"]["vi_current"]]
                edge_lo, edge_hi = r["launch"]["count"]
                cross = [line & 0x3fe for line in r["crossing"]["vi_current"]]
                event_lo, event_hi = (elapsed(x, r["start"]) for x in r["crossing"]["count"])
                write_lo, write_hi = (elapsed(x, r["start"]) for x in r["write"])
                cuts = [elapsed(x, r["start"]) for x in r["checkpoints"]]
                total = elapsed(r["end"], r["start"])
                if first8:
                    # These cuts must precede the closure and the end of active scanout.
                    cuts_in_window = cuts[2] < min(write_lo, 120000)
                else:
                    cuts_in_window = cuts[0] < write_lo <= write_hi < cuts[1]
                if (launch != [LAUNCH - 2, LAUNCH] or
                        not 0 <= elapsed(r["start"], edge_hi) <= elapsed(r["start"], edge_lo) <= 256 or
                        cross != [CLOSE - 2, CLOSE] or (r["line_after"] & 0x3fe) not in (CLOSE, CLOSE + 2)
                        or not 0 < event_lo <= event_hi <= write_lo <= write_hi < total < 2000000
                        or not cuts_in_window
                        or not 0 < r["cursor"] < STORE_BYTES or r["cursor"] % GROUP_BYTES
                        or not 0 < cuts[0] < cuts[1] < cuts[2] < total):
                    errors.append(f"{label}: beam, progress or Count brackets")
                if (not 0 < elapsed(r["sync"], r["end"]) < 1000 or
                        not 0 < elapsed(r["drain"][1], r["drain"][0]) < 2000000 or
                        not 0 < elapsed(r["drain"][2], r["drain"][1]) < 1000):
                    errors.append(f"{label}: separate SYNC or drain timing")
    return errors


def span(a, b):
    ticks = elapsed(a, b)
    return [ticks, ticks]


def measurements(r, *, first8=False):
    lo, hi = r["write"]
    first, half, third = r["checkpoints"]
    start, end = r["start"], r["end"]
    drain_start, drain_end, drain_sync = r["drain"]
    cursor = r["cursor"]
    cuts = (span(first, start), span(half, first), span(third, half))
    if first8:
        segments = dict(zip(("first_8k", "second_8k", "third_8k"), cuts, strict=True))
    else:
        segments = dict(zip(("first_64k", "second_64k", "third_64k"), cuts, strict=True))
        segments["fourth_64k"] = span(end, third)
    return dict(
        **segments,
        store=span(end, start), store_sync=span(r["sync"], end),
        to_write=[elapsed(lo, start), elapsed(hi, start)],
        after_write=[elapsed(end, hi), elapsed(end, lo)],
        bytes_at_write=[cursor, cursor], bytes_remaining=[STORE_BYTES - cursor] * 2,
        bytes_at_beam_edge=[max(0, cursor - GROUP_BYTES), cursor],
        drain=span(drain_end, drain_start), drain_sync=span(drain_sync, drain_end),
    )


def difference(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def diff_metrics(later, earlier):
    return {key: difference(value, earlier[key]) for key, value in later.items()}


def visit_measurements(visit, *, first8=False):
    m = {mode: {state: measurements(row, first8=first8) for state, row in states.items()}
         for mode, states in visit.items()}
    return dict(absolute=m,
                visible_minus_blank={state: diff_metrics(m["visible"][state], m["blank"][state]) for state in STATES},
                closing_minus_visible={state: diff_metrics(m["closing"][state], m["visible"][state]) for state in STATES},
                closing_minus_blank={state: diff_metrics(m["closing"][state], m["blank"][state]) for state in STATES},
                dirty_minus_clean={mode: diff_metrics(states["dirty"], states["clean"]) for mode, states in m.items()})


def envelope(reports, *, first8=False):
    def combine(records):
        if isinstance(records[0], list):
            return [min(r[0] for r in records), max(r[1] for r in records)]
        return {key: combine([r[key] for r in records]) for key in records[0]}
    return combine([visit_measurements(visit, first8=first8)
                    for data in reports for visit in data["visits"]])


def signed_errors(tested, reference):
    if isinstance(tested, list):
        return difference(tested, reference)
    return {key: signed_errors(value, reference[key]) for key, value in tested.items()}


def timing_issues(data, reference):
    errors = []
    for visit, arms in enumerate(data["visits"]):
        for mode, states in arms.items():
            for state, row in states.items():
                margins = {"first_64k": 512, "bytes_at_write": GROUP_BYTES}
                if (mode, state) != ("closing", "clean"):
                    margins.update(third_64k=512, store=512, drain=128)
                sample = measurements(row)
                for key, margin in margins.items():
                    lo, hi = reference["absolute"][mode][state][key]
                    a, b = sample[key]
                    if not lo - margin <= a <= b <= hi + margin:
                        errors.append(f"visit {visit} {mode}/{state} {key}: {a}..{b}, "
                                      f"qualified band {lo - margin}..{hi + margin}")
    return errors


def first8_timing_issues(tested, reference):
    comparisons = {"visible_minus_blank": STATES, "dirty_minus_clean": ("blank", "visible")}
    errors = []
    for contrast, arms in comparisons.items():
        for arm in arms:
            a, b = tested[contrast][arm]["first_8k"]
            lo, hi = reference[contrast][arm]["first_8k"]
            lo, hi = lo - FIRST8_MARGIN, hi + FIRST8_MARGIN
            if not lo <= a <= b <= hi:
                errors.append(f"{contrast}/{arm} first_8k: {a:+d}..{b:+d}, "
                              f"qualified band {lo:+d}..{hi:+d}")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[],
                        help="qualified console packets for signed comparison")
    parser.add_argument("--first8-gap", type=int, choices=FIRST8_GAPS,
                        help="decode first-pass packets from ROMs built with this same FIRST8_GAP")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true", help="require the stable timing bands")
    args = parser.parse_args()
    first8 = args.first8_gap is not None
    magic = FIRST8_MAGIC if first8 else MAGIC
    if args.check_timing and not args.reference:
        parser.error("--check-timing needs qualified --reference packets")
    try:
        data = decode(args.packet.read_bytes(), magic=magic)
        references = [decode(path.read_bytes(), magic=magic) for path in args.reference]
        if any(functional(reference, first8=first8) for reference in references):
            raise ValueError("Reference packets must pass the functional checks")
        # The suite can move the full fixture by an integral 2 MiB RDRAM
        # device while preserving all three relative and device offsets.
        placement = ("target", "victim", "screen")
        for reference in references:
            offset = data["target"] - reference["target"]
            if offset % 0x200000 or any(data[k] - reference[k] != offset for k in placement):
                raise SystemExit("Reference and measured packets need matching RDRAM placement")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    problems = functional(data, first8=first8)
    output = dict(issues=problems, ranges=envelope([data], first8=first8))
    if first8:
        output.update(extra_issue_slots_per_line=args.first8_gap, checkpoints_bytes=FIRST8_CUTS)
    if references:
        output["reference"] = envelope(references, first8=first8)
        output["signed_deviations"] = signed_errors(output["ranges"], output["reference"])
        output["timing_issues"] = (first8_timing_issues(output["ranges"], output["reference"]) if first8
                                   else timing_issues(data, output["reference"]))
    if not args.summary:
        output["report"] = data
    print(json.dumps(output, indent=2))
    if (args.check or args.check_timing) and problems:
        parser.exit(1)
    if args.check_timing and output["timing_issues"]:
        parser.exit(1)


if __name__ == "__main__":
    main()
