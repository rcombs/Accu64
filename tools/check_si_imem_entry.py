#!/usr/bin/env python3
"""Decode the dry IMEM launch scan and fit BANK from register samples alone."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from analyze_boot_divider import ISSUE, box, constrain, decode_marker, raw_bounds
from check_boot_local_horizontal import bank_fit
from check_pi_read_admission import passing_result
from check_si_imem_admission import INCOMPLETE, WITNESS, clocks, half, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
ROWS = {1: Struct(">i33I"), 2: Struct(">i34I"), 3: Struct(">i34I")}
MARKER = Struct(">9I")
PIF = Struct(">32I")
BANK_HEADER = Struct(">6I")
SCHEDULE = Struct(">iiI")
PROFILES = {1: (0x1B8, 0x1BC), 2: (0x1B8, 0x1BC), 3: (0x1C8, 0x1CC)}


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "IFL1"):
            raise ValueError("Expected a completed #559 IFL1 mailbox")
    if len(raw) < HEADER.size + PIF.size + WITNESS.size or raw[:4] != b"IFL1":
        raise ValueError("Invalid IFL1 header")
    (_, version, profile, stride, count, flags, horizontal, leap, ri, period,
     markers, groups, span, elapsed, worker, dispatch) = HEADER.unpack_from(raw)
    start = HEADER.size + PIF.size + WITNESS.size
    row_struct = ROWS.get(version)
    focus = version == 3
    expected_groups = 3 if focus else 2
    before_bytes = BANK_HEADER.size + 48 * MARKER.size + SCHEDULE.size if focus else 0
    if (row_struct is None or profile not in PROFILES[version]
            or (period, markers, groups, span) != (1972, 24, expected_groups, 1024)
            or stride != row_struct.size + groups * markers * MARKER.size + before_bytes
            or count > (52 if focus else 134)
            or len(raw) != start + stride * count or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid IFL1 packet layout")
    pif = PIF.unpack_from(raw, HEADER.size)
    witness = WITNESS.unpack_from(raw, HEADER.size + PIF.size)
    rows = []
    for i in range(count):
        offset = start + i * stride
        (target, phase, failure, error, *data) = row_struct.unpack_from(raw, offset)
        attempts = data.pop(0) if version >= 2 else None
        guard_lo, guard_hi, opened, written, paused, resume_lo, resume_hi, restored = data[:8]
        if version == 1:
            begin, marks, *anchor = data[8:14]
            launch = data[14:]
        else:
            launch = data[8:24]
            begin, marks, *anchor = data[24:]
        planned, planned_half, sentinel, entry, use, value = launch[:6]
        op, cl = launch[6:9], launch[9:12]
        if marks > groups * markers:
            raise ValueError(f"Invalid IFL1 marker count in visit {i}")
        row = dict(visit=i, requested_offset_count=Fraction(target, 4) if focus else target,
                         phase=phase, flags=failure, error=error,
                         attempts=attempts,
                         guard=(guard_lo, guard_hi, opened, written), ri=(paused, restored),
                         resume=(resume_lo, resume_hi), markers_begin=begin, anchor=anchor,
                         planned=(planned, planned_half), sentinel=sentinel, entry=entry,
                         use=use, value=value, opening=op, closing=cl, tags=launch[12:14],
                         markers=[MARKER.unpack_from(raw, offset + row_struct.size + j * MARKER.size)
                                  for j in range(marks)])
        if focus:
            before = offset + row_struct.size + groups * markers * MARKER.size
            begin, n, *anchor = BANK_HEADER.unpack_from(raw, before)
            if n > 2 * markers:
                raise ValueError(f"Invalid IFL1 pre-launch marker count in visit {i}")
            before += BANK_HEADER.size
            lo, hi, wait_lines = SCHEDULE.unpack_from(raw, before + 2 * markers * MARKER.size)
            row.update(pre_markers_begin=begin, pre_anchor=anchor, schedule_quarters=(lo, hi),
                       wait_lines=wait_lines, pre_markers=[MARKER.unpack_from(raw, before + j * MARKER.size)
                                                          for j in range(n)])
        rows.append(row)
    outcome = "failed" if flags & ~INCOMPLETE else "incomplete" if flags else "complete"
    return dict(profile=profile, flags=flags, outcome=outcome, count=count, horizontal=horizontal,
                leap=leap, ri=ri, period=period, markers_per_group=markers, groups=groups, span=span,
                elapsed_count=elapsed, worker=worker, dispatch=dispatch, pif=(pif[:16], pif[16:]),
                witness=witness, mailbox=mailbox, rows=rows,
                group_offsets=(0, 31, span) if focus else (0, span))


def rate_enclosure(bounds):
    """Constrain line period from the raw before and after visibility inequalities."""
    lower, upper = None, None
    for earlier, lo, _ in bounds:
        if lo is None:
            continue
        for later, _, hi in bounds:
            if hi is None:
                continue
            lines = later - earlier
            if lines > 0:
                limit = Fraction(hi - lo, lines)
                upper = limit if upper is None else min(upper, limit)
            elif lines < 0:
                limit = Fraction(hi - lo, lines)
                lower = limit if lower is None else max(lower, limit)
            elif lo > hi:
                return None
    return (lower, upper) if lower is not None and upper is not None and lower <= upper else None


def project_phase(row, packet, delay, opportunity_line=1):
    period = packet["period"]
    marks = packet["markers_per_group"]
    groups = packet.get("group_offsets", (0, packet["span"]))
    if len(row["markers"]) != marks * packet["groups"]:
        return dict(unresolved="Incomplete independent marker train")
    lo, hi = row["guard"][:2]
    base = (lo + signed(hi - lo) // 2) % (1 << 32)
    pre = (4 * signed(lo - base), 4 * signed(hi - base))
    first = round(Fraction(signed(row["markers"][0][2] - base), period))
    samples = []
    bounds = [(0, *pre)]
    for i, marker in enumerate(row["markers"]):
        actual_open = marker[2]
        words = tuple(value if j in (1, 4, 8) else signed(value - base) for j, value in enumerate(marker))
        cut = decode_marker(i, words)
        line = first + groups[i // marks] + i % marks
        if abs(words[2] - line * period) >= period // 2:
            return dict(unresolved="Ambiguous BANK line ordinal")
        if not all(h in (0, 1) for h in cut["halves"]):
            return dict(unresolved="Invalid BANK Count half")
        origin_age = (actual_open - packet["witness"][0]) % (1 << 32)
        cut["residue"] = (2 * origin_age + cut["halves"][0] + ISSUE) % 3
        samples.append((line, cut))
        if not cut["suppressed"]:
            for a, b in raw_bounds(cut, 0):
                nominal = 4 * line * period
                bounds.append((line, None if a is None else 4 * Fraction(a) - nominal,
                               None if b is None else 4 * Fraction(b) - nominal))
    rates = rate_enclosure(bounds)
    if rates is None:
        return dict(unresolved="Raw BANK samples do not bound a common local period")
    # Cadence labeling uses H_SYNC. The period interval comes entirely
    # from the raw visibility brackets, before fitting ROS1 return shape.
    raw = box(rates, *pre)
    for line, a, b in bounds:
        raw = constrain(raw, line, a, b)
        if not raw:
            return dict(unresolved="Inconsistent raw BANK enclosures")
    nominal_entry = 4 * signed(row["opening"][0] - base) + 2 * (half(row["opening"]) + delay)
    origin = 4 * period * opportunity_line - nominal_entry

    def summarize(regions):
        return [dict(edge_count=[(origin + min(p * opportunity_line + e for p, e in region)) / 4,
                                 (origin + max(p * opportunity_line + e for p, e in region)) / 4],
                     period_count=[period + min(p for p, _ in region) / 4,
                                   period + max(p for p, _ in region) / 4]) for region in regions]

    fits = dict(raw=summarize([raw]))
    for rotation in range(3):
        fits[f"shaped_{rotation}"] = summarize(bank_fit(samples, 0, rotation, [raw]))
    return dict(edge=fits, post_lines=(first, first + groups[-1] + marks - 1))


def analyze(packet):
    rows = []
    for row in packet["rows"]:
        opening, closing = row["opening"], row["closing"]
        if not opening[0] and not closing[0] or half(opening) is None or half(closing) is None:
            continue
        delay = 101 + (3 - row["phase"] % 3) % 3
        first = delay + half(opening)
        count_delta = signed(row["entry"] - opening[0]) - first // 2
        entry_lo = 2 * count_delta - (first & 1)
        report = dict(visit=row["visit"], phase=row["phase"], opening_half=half(opening),
                         return_half=half(closing), requested_offset_count=row["requested_offset_count"],
                         nominal_entry_half=first & 1, entry_count_excess=count_delta,
                         possible_entry_cpu_delays=(entry_lo, entry_lo + 1),
                         return_cpu_excess=clocks(opening, closing) - delay - 63,
                         **project_phase(row, packet, delay))
        if "pre_markers" in row and len(row["pre_markers"]) == 2 * packet["markers_per_group"]:
            base = row["pre_anchor"][0]
            line = round(Fraction(signed(row["guard"][1] - base), packet["period"])) + 1
            pre = dict(row, markers=row["pre_markers"], guard=row["pre_anchor"][:2])
            setup = dict(packet, groups=2, group_offsets=packet["group_offsets"][:2])
            report["pre_projection"] = project_phase(pre, setup, delay, line)
        rows.append(report)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Include failed or incomplete captures")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if not args.raw and (packet["flags"] or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
            raise ValueError(f"IFL1 {packet['outcome']} (see --raw)")
        print(json.dumps(dict(packet=packet, phase_analysis=analyze(packet)), indent=2, default=str))
    except ValueError as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
