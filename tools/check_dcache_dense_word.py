#!/usr/bin/env python3
"""Decode the DWS1 fixed-slot dense store and self-eviction comparison."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

ID = 2415
HEADER = struct.Struct(">27I")
ROW = struct.Struct(">37I")
MODES = ("closed", "visible")
PHASES = ("early", "late")
LENGTHS = (64, 128, 256, 512, 1024)


def elapsed(start, end):
    return (end - start) & 0xffffffff


def intersection(*bounds):
    lo = max(begin for begin, _ in bounds)
    hi = min(end for _, end in bounds)
    return [lo, hi] if lo <= hi else None


def decode_sample(words):
    (lines, age, anchor, witness, previous, beam, edge_lo, edge_hi,
     opening, close, sync, end_lo, end_beam, end_hi, ordered, word,
     prime, pre_errors, pre_first, pre_last, post_errors, post_first,
     post_last) = words
    return dict(lines=lines, programmed_age=age, programmed_line=anchor,
                edge=[previous, beam, edge_lo, edge_hi],
                opening_age=[elapsed(edge_hi, opening), elapsed(edge_lo, opening)],
                count=[opening, close, sync, ordered], issue=elapsed(opening, close),
                through_sync=elapsed(opening, sync), through_ordered_read=elapsed(opening, ordered),
                closing_beam=[end_beam, end_lo, end_hi], line_transitions=(end_beam - beam) // 2,
                witness_address=witness & 0x1fffffff, witness_word=word, prime=prime,
                tag_errors=[pre_errors, post_errors], first_last_pre_tags=[pre_first, pre_last],
                first_last_post_tags=[post_first, post_last])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DWS1 header")
    (magic, version, complete, expected, flags, stride, full, target, victim, origin,
     code, first_pc, *video) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x44575331, 1, ROW.size):
        raise ValueError("Invalid DWS1 header")
    if full not in (0, 1) or expected not in ((80,) if full else (12, 16)):
        raise ValueError("Invalid DWS1 profile or visit count")
    if complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid DWS1 packet length")
    rows = []
    seen = set()
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, mode, dense, phase, failed, horizontal, ri_before, ri_after, mi_before, mi_after,
         evicted_first, evicted_last, eviction_errors, data_errors) = row[:14]
        sample = decode_sample(row[14:])
        lines = sample["lines"]
        if visit > 1 or mode > 1 or dense > 1 or phase > 1:
            raise ValueError("Invalid DWS1 arm")
        if lines not in LENGTHS and not failed:
            raise ValueError("Invalid DWS1 prefix")
        key = visit, mode, phase, lines, dense
        if key in seen:
            raise ValueError("Duplicate DWS1 arm")
        seen.add(key)
        rows.append(dict(visit=visit, mode=MODES[mode], dense=bool(dense), phase=PHASES[phase],
                         flags=failed, horizontal=horizontal,
                         ri=[ri_before, ri_after], mi=[mi_before, mi_after],
                         eviction=[evicted_first, evicted_last], eviction_errors=eviction_errors,
                         data_errors=data_errors, **sample))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, expected=expected,
                flags=flags, full=bool(full), target=target, victim=victim, origin=origin,
                placement={name: dict(region=addr >> 20, page=addr >> 11, page_offset=addr & 0x7ff)
                           for name, addr in (("target", target), ("victim", victim), ("origin", origin))},
                code=code, first_pc=first_pc, vi=video[:-1], scan_hash=video[-1], rows=rows)


def contrasts(report):
    arms = {(r["visit"], r["phase"], r["lines"], r["mode"], r["dense"]): r
            for r in report["rows"] if not r["flags"]}
    keys = sorted({key[:3] for key in arms})
    for visit, phase, lines in keys:
        pairs = [arms.get((visit, phase, lines, mode, dense))
                 for mode in MODES for dense in (False, True)]
        if any(r is None for r in pairs):
            continue
        cs, cd, vs, vd = (r["issue"] for r in pairs)
        ages = [r["opening_age"] for r in pairs]
        yield dict(visit=visit, phase=phase, lines=lines, absolute=[cs, cd, vs, vd],
                   dense_minus_single=[cd - cs, vd - vs], visible_minus_closed=[vs - cs, vd - cd],
                   interaction=(vd - vs) - (cd - cs), same_halfline=len({r["edge"][1] for r in pairs}) == 1,
                   openings=ages, common_age=intersection(*ages),
                   scanlines=[r["line_transitions"] for r in pairs],
                   through_sync=[r["through_sync"] for r in pairs],
                   through_ordered_read=[r["through_ordered_read"] for r in pairs])


def prefix_deltas(pairs):
    """Subtract separately launched, phase-matched prefixes."""
    by_length = {(r["visit"], r["phase"], r["lines"]): r for r in pairs}
    for end in pairs:
        if end["lines"] == LENGTHS[0]:
            continue
        preceding = LENGTHS[LENGTHS.index(end["lines"]) - 1]
        start = by_length.get((end["visit"], end["phase"], preceding))
        if start is None or start["common_age"] is None or end["common_age"] is None:
            continue
        age = intersection(start["common_age"], end["common_age"])
        if age is None:
            continue
        cs, cd, vs, vd = (b - a for a, b in zip(start["absolute"], end["absolute"], strict=True))
        yield dict(visit=end["visit"], phase=end["phase"], prefixes=[preceding, end["lines"]],
                   common_age=age, issue_increment=[cs, cd, vs, vd],
                   visible_increment=[vs - cs, vd - cd], dense_increment=[cd - cs, vd - vs])


def phase_deltas(pairs):
    """Compare the two launch ages after matching each quartet separately."""
    by_phase = {(r["visit"], r["lines"], r["phase"]): r for r in pairs}
    for late in pairs:
        if late["phase"] != "late" or late["common_age"] is None:
            continue
        early = by_phase.get((late["visit"], late["lines"], "early"))
        if early is None or early["common_age"] is None:
            continue
        yield dict(visit=late["visit"], lines=late["lines"],
                   openings=[early["common_age"], late["common_age"]],
                   scanlines=[early["scanlines"], late["scanlines"]],
                   late_minus_early=[b - a for a, b in zip(early["absolute"], late["absolute"], strict=True)],
                   visible_contrast_shift=[b - a for a, b in
                                           zip(early["visible_minus_closed"], late["visible_minus_closed"], strict=True)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    report["contrasts"] = list(contrasts(report))
    report["prefix_deltas"] = list(prefix_deltas(report["contrasts"]))
    report["phase_deltas"] = list(phase_deltas(report["contrasts"]))
    print(json.dumps(report, indent=2))
    return int(bool(report["flags"]) or report["complete"] != report["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
