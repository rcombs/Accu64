#!/usr/bin/env python3
"""Decode #2843 quiet and active clean/dirty donor quartets."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_dirty_posted_train import edge_age, elapsed
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">29I")
ROW = Struct(">64I")
ACTIVE_ROW = Struct(">76I")
AGES = (42, 138)
GAPS = (0, 96)
DONORS = ("CC", "DC", "CD", "DD")
CELLS = [(age, gap, donors) for age in AGES for gap in GAPS for donors in range(len(DONORS))]
VIDEO = ("empty-v", "closed-h", "visible")
ACTIVE_AGES = (768, 1500)


def clear_of_refresh(row, vi):
    if vi[7:9] != (3093, 0x0c150c15) or row["ri_edge"][2] & ~0x10000 != 0x007e3634:
        return False
    if elapsed(row["open_pair"][1], row["open_pair"][0]) != 1:
        return False
    low, high = row["bank_age"]
    lines = low // 2979
    last = row.get("fourth", row["stamps"])[-1]
    return low >= lines * 2981 + 128 and high - lines * 2977 + elapsed(last, row["stamps"][0]) < 2850


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 2843 or mailbox["status"] or mailbox["parameter"] not in (5, 8):
            raise ValueError("Expected a #2843 mixed donor mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DPM1 header")
    h = HEADER.unpack_from(raw)
    active = h[0] == 0x44504D32
    layout = ACTIVE_ROW if active else ROW
    scope = 8 if active else 5
    if active:
        ages = (42, 768) if h[1] == 1 else ACTIVE_AGES
        cells = [(age, 0, donors, bank, mode) for bank in range(2) for mode in range(len(VIDEO))
                 for age in ages for donors in range(len(DONORS))]
    else:
        cells = CELLS
    if (h[0] not in (0x44504D31, 0x44504D32) or h[1] not in ((1, 2) if active else (1,))
            or h[2] != layout.size or h[4] != 2 * len(cells)
            or mailbox and mailbox["parameter"] != scope):
        raise ValueError("Unexpected DPM1 header")
    if h[3] > h[4] or len(raw) != HEADER.size + h[3] * layout.size:
        raise ValueError("Unexpected DPM1 length")

    rows = []
    for i, w in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        order, cell = divmod(i, len(cells))
        age, gap, donors, *screen = cells[len(cells) - 1 - cell if order else cell]
        if w[:3] != (order, gap, donors) or not w[3] and w[5] != age:
            raise ValueError(f"Unexpected DPM1 coordinate at visit {i}")
        row = dict(order=order, gap=gap, donors=DONORS[donors], flags=w[3], age=age,
                   tags=dict(pre=w[45:48], post=w[48:51], bulk_errors=[w[21], w[24]]),
                   donor_before=w[51:54], donor_after=w[54:57], errors=w[59:61],
                   words=[hex(word) for word in w[61:64]], ri=w[57:59], ri_edge=w[27:30],
                   beam=w[8:12], final_beam=w[15:18], next_beam=w[35:38],
                   open_pair=w[38:40], stamps=w[12:14] + w[40:45])
        rows.append(row)
        if active:
            bank, mode = screen
            if (w[64], w[65]) != (mode, h[10] + bank * 0x100000):
                raise ValueError(f"Unexpected scanout control at visit {i}")
            row.update(mode=VIDEO[mode], scan_bank="disjoint" if bank else "shared", scanout=w[65],
                       fourth=w[66:68], cause_after=w[68], fresh=w[69:76])
        if row["flags"]:
            continue
        start, end = w[12:14]
        first, open2, second, open3, third = w[40:45]
        row["open_age"] = edge_age(start, w[10:12])
        row["bank_age"] = edge_age(start, w[27:29])
        row["phase"] = (2 * (elapsed(start, h[7]) % 3) + elapsed(w[39], w[38]) - 1) % 6
        row["refresh_clear"] = clear_of_refresh(row, h[15:])
        row["spans"] = dict(first=elapsed(first, start), second=elapsed(second, open2),
                            third=elapsed(third, open3), first_to_second=elapsed(second, first),
                            second_to_third=elapsed(third, second), gap=elapsed(open2, first),
                            train=elapsed(end, start))
        if active:
            row["spans"]["fourth"] = elapsed(w[67], w[66])
            row["spans"]["third_to_fourth"] = elapsed(w[67], third)
    return dict(mailbox=mailbox, profile=scope, complete=h[3], expected=h[4], flags=h[5], elapsed=h[6],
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
