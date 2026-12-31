#!/usr/bin/env python3
"""Decode the CPU-visible MRR1 MI read reply scopes."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_read_admission import passing_result
    from .check_sysad_read_write import delta, half
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from check_sysad_read_write import delta, half
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">36I")
ROW = Struct(">22I")
MODES = ("train", "address-use", "sp-successor")
PHASES = 6


def decode(packet):
    mailbox = None
    if packet[:4] != b"MRR1":
        mailbox, packet = decode_mailbox(packet)
    if len(packet) < HEADER.size:
        raise ValueError("short MRR1 header")
    (magic, version, stride, count, expected, flags, mode, argument,
     origin, code, first, close, sp_status, elapsed, pending_before, pending_after,
     *guards) = HEADER.unpack_from(packet)
    if (magic != int.from_bytes(b"MRR1", "big") or version != 1 or stride != ROW.size
            or mode >= len(MODES) or len(packet) != HEADER.size + count * stride):
        raise ValueError("invalid MRR1 schema")
    rows = []
    for fields in ROW.iter_unpack(packet[HEADER.size:]):
        gap, length, arm, phase, error = fields[:5]
        bank, stamps = fields[5:9], fields[9:15]
        start_half, end_half = half(stamps), half(stamps[3:])
        actual_phase = (2 * (delta(stamps[0], origin) % 3) + start_half) % PHASES
        clocks = 2 * delta(stamps[3], stamps[0]) + end_half - start_half
        rows.append(dict(gap=gap, length=length, arm=arm, phase=phase, actual_phase=actual_phase,
                         flags=error, bank=bank, stamps=stamps, start_half=start_half, end_half=end_half,
                         clocks=clocks, words=fields[15:19], seeds=fields[19:21], bad_tags=fields[21],
                         bank_age=[2 * delta(stamps[0], bank[1]) + start_half - 1,
                                   2 * delta(stamps[0], bank[0]) + start_half]))
    return dict(mailbox=mailbox, mode=MODES[mode], argument=argument, expected=expected, flags=flags,
                origin=origin, code=code, first=first, close=close, sp_status=sp_status, elapsed=elapsed,
                pending=[pending_before, pending_after], dmem=guards[:6], video=guards[6:], rows=rows)


def contrasts(data):
    rows = {(r["gap"], r["length"], r["arm"], r["phase"]): r for r in data["rows"]}
    output = []
    for (gap, length, arm, phase), row in rows.items():
        if arm:
            key = gap, length, 0, phase
        elif length and data["mode"] == "train":
            key = gap, length - 1, 0, phase
        else:
            continue
        control = rows.get(key)
        if control is None:
            continue
        output.append(dict(gap=gap, length=length, arm=arm, phase=phase,
                           clocks=row["clocks"] - control["clocks"]))
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a complete passing guest verdict")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["contrasts"] = contrasts(data)
    print(json.dumps(data, indent=2))
    bad = (data["flags"] or len(data["rows"]) != data["expected"]
           or any(r["actual_phase"] != r["phase"] or r["flags"] for r in data["rows"]))
    return int(args.check and (bad or not data["mailbox"] or not passing_result(data["mailbox"])))


if __name__ == "__main__":
    raise SystemExit(main())
