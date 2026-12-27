#!/usr/bin/env python3
"""Decode #1286 PZF1 post-boot PIF fetch and LW cadence measurements."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">23I")
ROW = Struct(">33I")
LENGTHS = (0, 1, 2, 4, 8, 16, 24, 32)
DATA_ARMS = ("ALU", "LW", "LW-pair")
ARMS = len(LENGTHS) + len(DATA_ARMS)
PERIOD = 96
COUNT = PERIOD * ARMS
BASE_GAP = 176 * PERIOD
RAM = 0xBFC007C0
MASK = (1 << 32) - 1
PROFILES = (3, 4)
FETCH_MIN = 4934
FETCH_WORD = 354


def delta(later, earlier):
    return (later - earlier) & MASK


def half(stamps):
    return delta(stamps[1], stamps[0]) - 1


def ticks(earlier, index_a, later, index_b):
    return 2 * delta(later[index_b], earlier[index_a]) + half(later) - half(earlier)


def well_formed(stamps):
    return half(stamps) in (0, 1) and delta(stamps[2], stamps[0]) == 3


def read_row(w):
    phase, arm, address, nonzero, flags, ri0, ri1, control0, control1 = w[:9]
    t = w[9:]
    anchor_open, anchor_close, opening, closing = t[5:8], t[8:11], t[12:15], t[15:18]
    good_stamps = all(map(well_formed, (anchor_open, anchor_close, opening, closing)))
    elapsed = ticks(opening, 2, closing, 0) if good_stamps else None
    realized = ticks(anchor_close, 0, opening, 2) if good_stamps else None
    return dict(phase=phase, arm=arm, address=address, nonzero_mask=nonzero, flags=flags, ri=(ri0, ri1),
                control=(control0, control1), si=(t[0], t[20]), mi=(t[1], t[21]), quiet_start=t[2],
                bank=t[3:5], anchor_open=anchor_open, anchor_close=anchor_close, anchor_value=t[11],
                opening=opening, closing=closing, witness=t[18:20], post_count=t[22], extra_clock=t[23],
                opening_from_anchor_cpu=realized, elapsed_cpu=elapsed,
                opening_half=half(opening) if good_stamps else None, closing_half=half(closing) if good_stamps else None,
                phase_realized=realized % PERIOD if realized is not None else None,
                closing_phase=(realized + elapsed) % PERIOD if realized is not None else None)


def decode(data, check=False):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1286, "PZF1"):
            raise ValueError("Expected #1286 PZF1 mailbox")
    if len(data) < HEADER.size + ROW.size:
        raise ValueError("Truncated PZF1 packet")
    h = HEADER.unpack_from(data)
    _, version, profile, complete, flags, stride, elapsed, code, ram, control_pc = h[:10]
    if (data[:4] != b"PZF1" or version != 1 or profile not in PROFILES or stride != ROW.size
            or complete > COUNT or len(data) != HEADER.size + (1 + complete) * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid PZF1 packet layout")
    rehearsal = read_row(ROW.unpack_from(data, HEADER.size))
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size + ROW.size:])):
        row = read_row(w)
        cell = COUNT - 1 - i if profile == PROFILES[1] else i
        phase, arm = divmod(cell, ARMS)
        if (row["phase"], row["arm"]) != (phase, arm):
            raise ValueError(f"Row {i} does not follow the PZF1 launch plan")
        length = LENGTHS[arm] if arm < len(LENGTHS) else None
        expected_pc = RAM - 4 * length if length is not None else control_pc
        if row["address"] != expected_pc:
            raise ValueError(f"Row {i} launched at an unexpected address")
        earliest = (phase + FETCH_MIN + length * FETCH_WORD + PERIOD - 1) // PERIOD * PERIOD - phase if length is not None else None
        residual = row["elapsed_cpu"] - earliest if earliest is not None and row["elapsed_cpu"] is not None else None
        rows.append(dict(index=i, length=length, treatment="fetch" if length is not None else DATA_ARMS[arm - len(LENGTHS)],
                         earliest_return_cpu=earliest, excess_return_cpu=residual, **row))

    if check:
        if (flags or complete != COUNT or ram != RAM or h[22] or
                any(h[i] != h[i + 1] for i in (12, 14, 16, 18, 20)) or
                mailbox and not passing_result(mailbox["result"])):
            raise ValueError(f"PZF1 selector {profile} flags {flags:#x}, {complete}/{COUNT} visits")
        for row in (rehearsal, *rows):
            if (row["flags"] or row["nonzero_mask"] or row["opening_from_anchor_cpu"] != BASE_GAP + row["phase"]
                    or row["witness"] != (0x53A9, 0) or row["control"] != (h[20], h[20])):
                raise ValueError(f"PZF1 failed validation at phase {row['phase']} arm {row['arm']}")
    return dict(profile=profile, complete=complete, flags=flags, elapsed_count=elapsed, code=code, ram=ram,
                control_pc=control_pc, stub=h[10:12], si=h[12:14], mi=h[14:16], mi_mask=h[16:18],
                si_dram=h[18:20], control=h[20:22], restore_mask=h[22], mailbox=mailbox,
                rehearsal=rehearsal, rows=rows)


def contrasts(packet):
    pairs = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"] and r["elapsed_cpu"] is not None:
            pairs[r["phase"]][r["arm"]] = r
    result = []
    for phase, group in sorted(pairs.items()):
        for low, high in ((0, 1), (0, 2), (0, 8), (0, 16), (0, 24), (0, 32), (8, 24), (16, 32)):
            a, b = (group.get(LENGTHS.index(n)) for n in (low, high))
            if a and b:
                result.append(dict(phase=phase, short=low, long=high, rows=[a["index"], b["index"]],
                                   delta_cpu=b["elapsed_cpu"] - a["elapsed_cpu"],
                                   closing_phases=[a["closing_phase"], b["closing_phase"]]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(path.read_bytes(), args.check) for path in args.packets]
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(dict(packets=packets, contrasts=[contrasts(p) for p in packets]), indent=2))


if __name__ == "__main__":
    main()
