#!/usr/bin/env python3
"""Decode DPC read pairs, their Count anchors and signed CPU-clock contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">19I")
ROW = Struct(">32I")
PAIRS = ("empty", "status", "clock", "status-clock", "clock-status", "status-status", "clock-clock")
SCHEDULES = ("adjacent", "spacer", "dependent")
REGISTERS = (None, "status", "clock")
ADDRESSES = ((0, 0), (1, 0), (2, 0), (1, 2), (2, 1), (1, 1), (2, 2))
PHASES = 6
IDLE_CELLS = len(PAIRS) * len(SCHEDULES)
PER_VISIT = (IDLE_CELLS + 4) * PHASES


def count_delta(close, start):
    return (close - start) & 0xffffffff


def clocks(stamps):
    a, b = count_delta(stamps[1], stamps[0]), count_delta(stamps[2], stamps[1])
    c, d = count_delta(stamps[4], stamps[3]), count_delta(stamps[5], stamps[4])
    if (a in (1, 2) and b in (2, 3) and a + b == 4 and
            c in (1, 2) and d in (1, 2) and c + d == 3):
        return 2 * count_delta(stamps[3], stamps[2]) + c - a, (a - 1, c - 1)
    return None, None


def decode(raw):
    magic = raw[:4]
    if len(raw) < HEADER.size or magic not in (b"DRP1", b"DRP2"):
        raise ValueError("Invalid DPC read-pair header")
    (_, stride, total, complete, flags, code, opening, load, close, command, end,
     vi_control, vi_h, vi_v, sp_before, sp_after, ri_before, ri_after, elapsed) = HEADER.unpack_from(raw)
    if ((stride, total) != (ROW.size, 2 * PER_VISIT) or complete > total or
            len(raw) != HEADER.size + complete * stride or
            (code, opening, load, close, command, end) !=
            (0x801db000, 0x801db180, 0x801db1a4, 0x801db1b8, 0x1ba000, 0x1ba3f0)):
        raise ValueError("Unexpected DRP1 layout")
    if complete and (vi_control, vi_h, vi_v) != (0, 0, 0x03ff0000):
        raise ValueError("Unexpected DRP1 stopped VI state")
    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit = i // PER_VISIT
        cell, phase = divmod(total - i - 1 if visit else i, PHASES)
        active = cell >= IDLE_CELLS
        pair, schedule = (cell - IDLE_CELLS, 0) if active else divmod(cell, len(SCHEDULES))
        if w[:5] != (visit, phase, active, pair, schedule) or w[31] != (end if active else 0):
            raise ValueError(f"Unexpected DRP1 visit at row {i}")
        stamp = w[12:18]
        computed, halves = clocks(stamp)
        actual_phase = 2 * (stamp[2] % 3) + halves[0] if halves else None
        if not w[6] and (computed != w[5] or actual_phase != phase):
            raise ValueError(f"Inconsistent Count halves at row {i}")
        ri_anchored = magic == b"DRP2" and not active
        bracket = list(w[18:20])
        age = count_delta(stamp[2], bracket[1])
        if ri_anchored and not w[6] and (not bracket[1] or count_delta(bracket[1], bracket[0]) > 96
                                         or not 4096 <= age <= 4192):
            raise ValueError(f"Inconsistent RI edge aperture at row {i}")
        rows.append(dict(visit=visit, phase=phase, actual_phase=actual_phase, active=active, pair=PAIRS[pair],
                         schedule=SCHEDULES[schedule], clocks=computed, flags=w[6], stamps=list(stamp),
                         count=[stamp[2], stamp[3]], halves=halves,
                         offer=None if ri_anchored else bracket,
                         open_after_offer=None if ri_anchored else age,
                         ri_edge=bracket if ri_anchored else None,
                         open_after_ri_edge=age if ri_anchored else None,
                         registers=[REGISTERS[r] for r in ADDRESSES[pair]], values=list(w[20:22]),
                         uses=list(w[22:25]), tags_before=list(w[25:28]), tags_after=list(w[28:31]),
                         dpc_before=w[7], dpc_after=w[8], current=w[9], mi=w[10], ack=w[11]))
    return dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), total=total, complete=complete, flags=flags, code=code,
                open_pc=opening, load_pc=load, close_pc=close, command=command, end=end,
                vi=[vi_control, vi_h, vi_v], sp=[sp_before, sp_after], ri=[ri_before, ri_after],
                elapsed_count=elapsed, rows=rows)


def compare(report):
    rows = {(r["visit"], r["phase"], r["active"], r["pair"], r["schedule"]): r["clocks"]
            for r in report["rows"] if not r["flags"]}
    comparisons = []
    for (visit, phase, active, pair, schedule), sample in rows.items():
        if pair == "empty":
            continue
        base = (visit, phase, active)
        empty = rows.get((*base, "empty", schedule))
        adjacent = rows.get((*base, pair, "adjacent"))
        spacer = rows.get((*base, pair, "spacer"))
        idle = rows.get((visit, phase, False, pair, schedule))
        singles = [rows.get((*base, reg, schedule)) for reg in pair.split("-")]
        comparisons.append(dict(
            visit=visit, phase=phase, active=active, pair=pair, schedule=schedule,
            clocks=sample, minus_empty=sample - empty if empty is not None else None,
            minus_adjacent=sample - adjacent if adjacent is not None else None,
            dependent_minus_spacer=sample - spacer if schedule == "dependent" and spacer is not None else None,
            active_minus_idle=sample - idle if active and idle is not None else None,
            pair_minus_singles=sample + empty - sum(singles)
            if len(singles) == 2 and empty is not None and None not in singles else None,
        ))
    return comparisons


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete visits and clear functional flags")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["comparisons"] = compare(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))
    return int(args.check and (report["flags"] or report["complete"] != report["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
