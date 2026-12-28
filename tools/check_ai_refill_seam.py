#!/usr/bin/env python3
"""Decode ARS1's one-shot AI, row-history and SP observations."""

import argparse
import json
from pathlib import Path

from check_ai_refill_arbiter import (
    HEADER, HEADER_NAMES, KEY, ROW, ROW_NAMES, SETTLEMENT, analyse, delta, pairs,
)
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox


def load(path):
    raw = unwrap(Path(path).read_bytes())
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    header = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (0x41525331, 1, ROW.size):
        raise ValueError("Invalid ARS1 packet header")
    rows = []
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(ROW_NAMES + SETTLEMENT, words, strict=True))
        row["sp_age"] = delta(row["sp_age"], 0)
        rows.append(row)
    if len(rows) != header["count"]:
        raise ValueError("Incomplete ARS1 packet")
    if mailbox:
        flags = header["flags"]
        expected = (4044, header["profile"], [2 if flags else 1, flags, 0, 0])
        if (mailbox["id"], mailbox["parameter"], mailbox["result"]) != expected:
            raise ValueError("ARS1 mailbox verdict differs from its packet")
    return header, rows


def report(path):
    header, raw = load(path)
    rows = analyse(raw, header)
    for row in rows:
        schedule = row["schedule"]
        target = 0x80380 if schedule["pair"] else 0x002a0
        dac = row["dac_before"]
        row["dac_target"] = target
        distance = (dac & 0xffff) - (target & 0xffff)
        row["dac_target_match"] = not ((dac ^ target) & 0x80000) and abs(distance) <= 16
        row["placement"] = ("lower", "seam", "upper")[schedule["last"]]
    history = pairs(rows)
    for pair in history:
        difference = pair["upper_minus_lower_count"]
        eligible = pair["both_dac_targets_matched"] and pair["common_probe_count"]
        pair["row_signature"] = None
        if eligible and 3 <= abs(difference) <= 4:
            pair["row_signature"] = "lower" if difference > 0 else "upper"
    return {"header": header, "rows": rows, "row_history": history}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--check", action="store_true", help="require matching guest verdicts")
    args = parser.parse_args()
    result = report(args.packet)
    captures = [result]
    if args.reciprocal:
        other = report(args.reciprocal)
        captures.append(other)
        if {result["header"]["profile"], other["header"]["profile"]} != {1, 2}:
            raise ValueError("Wrong ARS1 reciprocal selectors")
        def schedule(capture):
            return [tuple(row["schedule"][key] for key in KEY) for row in capture["rows"]]

        if schedule(result) != list(reversed(schedule(other))):
            raise ValueError("ARS1 reciprocal schedules differ")
    print(json.dumps(result, indent=2))
    if args.check and any(c["header"]["flags"] or not c["rows"] for c in captures):
        parser.exit(1, "ARS1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
