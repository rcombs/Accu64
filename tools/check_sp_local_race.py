#!/usr/bin/env python3
"""Decode the phase-crossed SLR1 word, bridge and XBUS observations."""

import argparse
import json
from pathlib import Path

from check_sp_local_port import CUTS, CURRENT_FIELDS, HEADER, HEADER_STRUCT, ROW_CURRENT, analyse
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox


KEY = ("mode", "phase", "placement", "cut", "cpu", "rsp")
SCHEDULE = CUTS + tuple((40, n) for n in range(50, 63)) + tuple((24, n) for n in range(0, 45, 4))
SCHEDULE += ((24, 5), (24, 6), (24, 7), CUTS[3])


def load(path):
    raw = unwrap(Path(path).read_bytes())
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    head = dict(zip(HEADER, HEADER_STRUCT.unpack_from(raw), strict=True))
    if (head["magic"], head["version"], head["stride"]) != (0x534c5231, 1, ROW_CURRENT.size):
        raise ValueError("Invalid SLR1 packet header")
    rows = [dict(zip(CURRENT_FIELDS, words, strict=True))
            for words in ROW_CURRENT.iter_unpack(raw[HEADER_STRUCT.size:])]
    if len(rows) != head["count"]:
        raise ValueError("Incomplete SLR1 packet")
    if mailbox:
        expected = [2 if head["flags"] else 1, head["flags"], 0, 0]
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["result"]) != (
            0, 4050, head["profile"], expected
        ):
            raise ValueError("SLR1 mailbox verdict differs from the packet")
    return head, rows


def report(path):
    head, raw = load(path)
    rows = analyse(raw, SCHEDULE)
    for row in rows:
        lo, hi = row["tap_count"]
        row["cpu_reply_count"] = hi - lo
        if row["cpu_role"] == "opposite-bank-read":
            row["cpu_word"] = row["local"] ^ 0x1000
        elif row["cpu_role"] == "disjoint-read":
            row["cpu_word"] = 0x650
        elif row["cpu_role"] in ("local-read", "local-write"):
            row["cpu_word"] = row["local"]
    return {"header": head, "rows": rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--check", action="store_true", help="require passing guest verdicts")
    args = parser.parse_args()
    captures = [report(args.packet)]
    if args.reciprocal:
        captures.append(report(args.reciprocal))
        if {c["header"]["profile"] for c in captures} != {1, 2}:
            raise ValueError("Wrong SLR1 reciprocal selectors")
        forward, reverse = ([tuple(r[k] for k in KEY) for r in c["rows"]] for c in captures)
        if forward != list(reversed(reverse)):
            raise ValueError("SLR1 reciprocal schedules differ")
    print(json.dumps(captures[0], indent=2))
    if args.check and any(c["header"]["flags"] or not c["rows"] for c in captures):
        parser.exit(1, "SLR1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
