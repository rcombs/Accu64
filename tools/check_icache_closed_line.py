#!/usr/bin/env python3
"""Decode ICL1 and compare reciprocal, phase-matched refill intervals."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_icache_demand_locality import DEVICES, elapsed, intersection

ID = 2414
HEADER = struct.Struct(">172I")
ROW = struct.Struct(">35I")
MODES = ("empty", "passing")
PLACEMENTS = ("near_24000", "far_80000")
PHASES = ("before", "edge_before", "edge_after", "after", "late", "late_24",
          "crossing_16", "noncrossing_16")
SWEEP_AGES = tuple(range(2900, 2979, 6))
SWEEP_PHASES = tuple(f"age_{age}" for age in SWEEP_AGES) + ("late",)
BASELINE = {"crossing_16": "noncrossing_16", "noncrossing_16": "noncrossing_16"}
ROWS = 2 * len(MODES) * len(PLACEMENTS) * len(PHASES) * 2
SWEEP_ROWS = 2 * len(MODES) * len(SWEEP_PHASES) * 2
KEY = ("visit", "placement", "phase")


def relative(origin, count):
    return elapsed(origin - 0x80000000, count) - 0x80000000


def edge_ages(stamp, anchor, edge, next_edge, anchor_line, line):
    _, _, lo, hi = edge
    if edge[1] == line:
        return [relative(hi, stamp), relative(lo, stamp)], "observed"
    if anchor_line != line - 2 or next_edge[1] != line + 2:
        return None, None
    # Neighboring steady NTSC lines bracket the intervening edge by their
    # midpoint, allowing a Count tick in either direction for rounding.
    before_lo, before_hi = (relative(stamp, v) for v in anchor)
    next_lo, next_hi = (relative(stamp, v) for v in next_edge[2:])
    return [-((before_hi + next_hi + 1) // 2 + 1),
            -((before_lo + next_lo) // 2 - 1)], "interpolated"


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated ICL1 header")
    (magic, version, count, flags, stride, runner, opening, pair, close, scan,
     tv, modes, *states) = HEADER.unpack_from(raw)
    if magic != 0x49434c31 or version not in (1, 2) or stride != ROW.size or modes != len(MODES):
        raise ValueError("Invalid ICL1 header")
    phases = PHASES if version == 1 else SWEEP_PHASES
    expected = ROWS if version == 1 else SWEEP_ROWS
    if count > expected or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Invalid ICL1 packet size")
    rows = []
    slot_keys = set()
    for values in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, mode, placement, phase, collide, line, a, b, failed,
         previous, lo, hi, beam, start, end, after, after_count, ret_a, ret_b,
         age, anchor_line, gate_lo, gate_hi, tag_a, tag_b,
         *witnesses) = values
        if (visit > 1 or mode >= len(MODES) or placement >= len(PLACEMENTS)
                or phase >= len(phases) or collide > 1):
            raise ValueError("Invalid ICL1 visit metadata")
        if version == 2 and not failed:
            programmed = (line - 2, SWEEP_AGES[phase]) if phase < len(SWEEP_AGES) else (line, 768)
            if placement != 1 or (anchor_line, age) != programmed:
                raise ValueError("Invalid ICL1 far sweep schedule")
        slot = (visit, mode, placement, phase, collide)
        if slot in slot_keys:
            raise ValueError("Duplicate ICL1 visit")
        slot_keys.add(slot)
        edge, next_edge = witnesses[:4], witnesses[4:8]
        open_age, source = edge_ages(start, (lo, hi), edge, next_edge, beam, line)
        close_age, _ = edge_ages(end, (lo, hi), edge, next_edge, beam, line)
        rows.append(dict(visit=visit, mode=MODES[mode], placement=PLACEMENTS[placement],
                         phase=phases[phase], collide=bool(collide), line=line, flags=failed,
                         physical_helpers=[a & 0x1fffffff, b & 0x1fffffff],
                         helper_pcs=[a, b], anchor=[previous, beam, lo, hi],
                         programmed=[anchor_line, age], gate=[gate_lo, gate_hi],
                         count=[start, end], elapsed=elapsed(start, end),
                         post_beam=[after, after_count], returns=[ret_a, ret_b],
                         edge=edge, next_edge=next_edge, edge_source=source,
                         open_age=open_age, close_age=close_age, tags=[tag_a, tag_b],
                         ri=witnesses[8:]))
    snapshots = [dict(zip(DEVICES, states[i:i + len(DEVICES)], strict=True))
                 for i in range(0, len(states), len(DEVICES))]
    return dict(sha256=sha256(raw).hexdigest(), version=version, complete=count, flags=flags, tv=tv, scan=scan,
                pcs=dict(runner=runner, open=opening, pair=pair, close=close),
                snapshots=snapshots, rows=rows)


def contrasts(report):
    keys = {tuple(row[k] for k in KEY) for row in report["rows"] if not row["flags"]}
    groups = {(tuple(row[k] for k in KEY), row["mode"], row["collide"]): row
              for row in report["rows"] if not row["flags"]}

    def penalty(key, mode):
        warm, cold = (groups.get((key, mode, collide)) for collide in (False, True))
        return None if warm is None or cold is None else cold["elapsed"] - warm["elapsed"]

    for key in sorted(keys):
        rows = [groups.get((key, mode, collide)) for mode in MODES for collide in (False, True)]
        if any(row is None for row in rows):
            continue
        empty_warm, empty_cold, passing_warm, passing_cold = (row["elapsed"] for row in rows)
        apertures = [row["open_age"] for row in rows]
        visit, placement, phase = key
        baseline = BASELINE.get(phase, "late")
        references = [penalty((visit, placement, baseline), mode) for mode in MODES]
        penalties = [empty_cold - empty_warm, passing_cold - passing_warm]
        yield (dict(zip(KEY, key, strict=True)) |
               dict(empty=penalties[0], passing=penalties[1],
                    interaction=penalties[1] - penalties[0],
                    baseline=baseline,
                    increments=[actual - reference if reference is not None else None
                                for actual, reference in zip(penalties, references, strict=True)],
                    absolute=[row["elapsed"] for row in rows], openings=apertures,
                    closings=[row["close_age"] for row in rows],
                    common_age=intersection(*apertures) if all(apertures) else None,
                    same_ri_before_bank=len({row["ri"][0] & 0x10000 for row in rows}) == 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = list(contrasts(report))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    expected = ROWS if report["version"] == 1 else SWEEP_ROWS
    return int(bool(report["flags"]) or report["complete"] != expected)


if __name__ == "__main__":
    raise SystemExit(main())
