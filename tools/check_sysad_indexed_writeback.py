#!/usr/bin/env python3
"""Decode IVW1 indexed and hit writeback spans and follower controls."""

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

HEADER = Struct(">48I")
ROW = Struct(">8B24I")
OPS = ("sham", "indexed", "hit")
TAILS = ("issue", "alu", "MI_VERSION")
ISSUE_SLOT = 80
PHASES = 6


def decode_visit(fields, origin):
    own, op, dirty, post, gap, tail, phase, status = fields[:8]
    live = fields[8:27]
    bank, stamps, tags = live[4:8], live[8:14], live[14:16]
    first_half, last_half = half(stamps), half(stamps[3:])
    clocks = 2 * delta(stamps[3], stamps[0]) + last_half - first_half
    actual_phase = (2 * (delta(stamps[0], origin) % 3) + first_half) % PHASES
    return dict(own=bool(own), op=OPS[op], dirty=bool(dirty), post=post, gap=gap,
                     tail=TAILS[tail], phase=phase, actual_phase=actual_phase, flags=status,
                     bank=bank, stamps=stamps, tags=tags, value=live[16], primer=live[17],
                     i_tag_errors=live[18], words=fields[27:31], sp_word=fields[31], clocks=clocks,
                     bank_age=[2 * delta(stamps[0], bank[1]) + first_half - 1,
                               2 * delta(stamps[0], bank[0]) + first_half])


def decode(packet):
    mailbox = None
    if packet[:4] != b"IVW1":
        mailbox, packet = decode_mailbox(packet)
    if len(packet) < HEADER.size:
        raise ValueError("short IVW1 packet")
    (magic, version, stride, count, expected, flags, profile, posted, origin, code,
     opening, issue, elapsed, prepared, pending, sp_status, *saved) = HEADER.unpack_from(packet)
    if (magic != int.from_bytes(b"IVW1", "big") or version != 1 or stride != ROW.size
            or count > expected or len(packet) != HEADER.size + count * stride):
        raise ValueError("invalid IVW1 packet layout")
    rows = [decode_visit(fields, origin) for fields in ROW.iter_unpack(packet[HEADER.size:])]
    for row in rows:
        row["post"] = bool(row["post"])
    return dict(mailbox=mailbox, profile=profile, post_test=posted, expected=expected, flags=flags,
                origin=origin, code=code, opening=opening, issue=issue, elapsed=elapsed,
                prepared=prepared, pending=pending, sp_status=sp_status, saved=saved, rows=rows)


def coordinates(r):
    return tuple(r[field] for field in ("own", "op", "dirty", "post", "phase", "gap", "tail"))


def contrasts(data):
    cells = {coordinates(r): r for r in data["rows"]}
    differences = []
    for coord, mi in cells.items():
        if mi["tail"] != "MI_VERSION":
            continue
        alu = cells.get((*coord[:-1], "alu"))
        issue = cells.get((*coord[:-2], 0, "issue"))
        if alu is None or issue is None:
            continue
        delay = alu["clocks"] - (ISSUE_SLOT + 3 + mi["gap"])
        phase = (mi["phase"] + ISSUE_SLOT + 1 + mi["gap"] + delay) % PHASES
        sham = cells.get((mi["own"], "sham", False, False, (phase - ISSUE_SLOT - 1) % PHASES,
                          0, "MI_VERSION"))
        quiet = cells.get((mi["own"], "sham", False, False, (phase - ISSUE_SLOT - 1) % PHASES, 0, "alu"))
        differences.append(dict(zip(("own", "op", "dirty", "post", "phase", "gap"), coord[:-1]),
                                issue=issue["clocks"], alu=alu["clocks"], close=mi["clocks"],
                                projected_phase=phase, delay=delay, mi_cost=mi["clocks"]-alu["clocks"],
                                excess=(mi["clocks"]-alu["clocks"]-sham["clocks"]+quiet["clocks"]
                                        if sham is not None and quiet is not None else None)))
    return differences


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a complete passing guest verdict")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["contrasts"] = contrasts(data)
    print(json.dumps(data, indent=2))
    bad = (data["flags"] or len(data["rows"]) != data["expected"] or
           any(r["flags"] or r["phase"] != r["actual_phase"] for r in data["rows"]))
    return int(args.check and (bad or not data["mailbox"] or not passing_result(data["mailbox"])))


if __name__ == "__main__":
    raise SystemExit(main())
