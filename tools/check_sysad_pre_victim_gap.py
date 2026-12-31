#!/usr/bin/env python3
"""Decode PGV1 indexed writeback timing by prior destination and SW gap."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_sysad_indexed_writeback import ROW, decode_visit, passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">56I")
SINKS = ("NOP", "DMEM", "VI", "RAM")


def decode(packet):
    mailbox = None
    if packet[:4] != b"PGV1":
        mailbox, packet = decode_mailbox(packet)
    if len(packet) < HEADER.size:
        raise ValueError("short PGV1 packet")
    (magic, version, stride, count, expected, flags, profile, origin, code, opening,
     issue, elapsed, prepared, pending, sp_status, *saved) = HEADER.unpack_from(packet)
    if ((magic, version, stride) != (int.from_bytes(b"PGV1", "big"), 1, ROW.size)
            or profile not in range(5) or count > expected or len(packet) != HEADER.size + count * stride):
        raise ValueError("invalid PGV1 packet layout")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (4108, profile):
        raise ValueError("PGV1 header disagrees with mailbox")
    rows = [decode_visit(fields, origin) for fields in ROW.iter_unpack(packet[HEADER.size:])]
    for row in rows:
        if row["post"] not in range(len(SINKS)) or row["phase"] not in range(6):
            raise ValueError("invalid PGV1 visit identity")
        row["sink"] = SINKS[row["post"]]
        row["sink_word"] = row.pop("sp_word")
        # The matching no-store slot uses the same issue and follower PCs.
        row["store_pc"] = issue - 4 * (row["gap"] + 1) if row["post"] else None
    return dict(mailbox=mailbox, profile=profile, expected=expected, flags=flags,
                origin=origin, code=code, opening=opening, issue=issue, elapsed=elapsed,
                prepared=prepared, pending=pending, sp_status=sp_status, targets=saved[:4],
                saved=saved[4:], rows=rows)


def coordinates(row):
    return tuple(row[field] for field in ("own", "sink", "gap", "op", "dirty", "tail", "phase"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a complete passing guest verdict")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    print(json.dumps(data, indent=2))
    bad = (data["flags"] or not data["rows"] or len(data["rows"]) != data["expected"]
           or any(r["flags"] or r["phase"] != r["actual_phase"] for r in data["rows"]))
    return int(args.check and (bad or not data["mailbox"] or not passing_result(data["mailbox"])))


if __name__ == "__main__":
    raise SystemExit(main())
