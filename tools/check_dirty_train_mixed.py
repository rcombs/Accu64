#!/usr/bin/env python3
"""Decode #2843 parameter 5's clean/dirty donor quartets."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_dirty_posted_train import edge_age, elapsed
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">29I")
ROW = Struct(">64I")
AGES = (42, 138)
GAPS = (0, 96)
DONORS = ("CC", "DC", "CD", "DD")
CELLS = [(age, gap, donors) for age in AGES for gap in GAPS for donors in range(len(DONORS))]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (2843, 5, 0, "DPM1"):
            raise ValueError("Expected the #2843 parameter-5 DPM1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DPM1 header")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x44504D31, 1, ROW.size) or h[4] != 2 * len(CELLS):
        raise ValueError("Unexpected DPM1 header")
    if h[3] > h[4] or len(raw) != HEADER.size + h[3] * ROW.size:
        raise ValueError("Unexpected DPM1 length")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        order, cell = divmod(i, len(CELLS))
        age, gap, donors = CELLS[len(CELLS) - 1 - cell if order else cell]
        if w[:3] != (order, gap, donors):
            raise ValueError(f"Unexpected DPM1 coordinate at visit {i}")
        row = dict(order=order, gap=gap, donors=DONORS[donors], flags=w[3], age=age,
                   tags=dict(pre=w[45:48], post=w[48:51], bulk_errors=[w[21], w[24]]),
                   donor_before=w[51:54], donor_after=w[54:57], errors=w[59:61],
                   words=[hex(word) for word in w[61:64]], ri=w[57:59], ri_edge=w[27:30],
                   beam=w[8:12], final_beam=w[15:18], next_beam=w[35:38],
                   open_pair=w[38:40], stamps=w[12:14] + w[40:45])
        rows.append(row)
        if row["flags"]:
            continue
        start, end = w[12:14]
        first, open2, second, open3, third = w[40:45]
        row["open_age"] = edge_age(start, w[10:12])
        row["bank_age"] = edge_age(start, w[27:29])
        row["phase"] = (2 * (elapsed(start, h[7]) % 3) + elapsed(w[39], w[38]) - 1) % 6
        row["spans"] = dict(first=elapsed(first, start), second=elapsed(second, open2),
                            third=elapsed(third, open3), first_to_second=elapsed(second, first),
                            second_to_third=elapsed(third, second), gap=elapsed(open2, first),
                            train=elapsed(end, start))
    return dict(mailbox=mailbox, complete=h[3], expected=h[4], flags=h[5], elapsed=h[6],
                clock_origin=h[7], addresses=dict(zip(
                    ("target", "victim", "scanout", "code", "first", "second", "third"), h[8:15])),
                vi=h[15:], rows=rows)


def passes(report):
    if report["flags"] or report["complete"] != report["expected"]:
        return False
    mailbox = report["mailbox"]
    if mailbox is None or mailbox["result"] == [1, 0, 0, 0]:
        return True
    kind, value, low, high = mailbox["result"]
    return kind == 8 and elapsed(value, low) <= elapsed(high, low)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing ROM verdict")
    args = parser.parse_args()
    report = decode(args.capture.read_bytes())
    print(json.dumps(report, indent=2))
    return int(args.check and not passes(report))


if __name__ == "__main__":
    raise SystemExit(main())
