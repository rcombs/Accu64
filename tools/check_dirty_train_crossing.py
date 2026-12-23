#!/usr/bin/env python3
"""Decode the allocating-store cuts from #2843 parameter 2."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_dirty_posted_train import edge_age, elapsed, overlaps
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">66I")
ROW = Struct(">80I")
LATE = [(age, prefix, post) for age in (52, 76) for prefix in range(163, 168) for post in (0, 1)]
SCHEDULES = {
    4 * (13 * (86 - first) + len(LATE)):
        [(age, prefix, 0) for age in range(46, 83, 3) for prefix in range(first, 86)] + LATE
    for first in (78, 80)
}
SPANS = ("prefix", "allocation", "whole", "tail")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (2843, 2, 0, "DPX1"):
            raise ValueError("Expected the #2843 parameter-2 DPX1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DPX1 header")
    h = HEADER.unpack_from(raw)
    cases = SCHEDULES.get(h[4])
    if (h[0], h[1], h[2]) != (0x44505831, 1, ROW.size) or cases is None:
        raise ValueError("Unexpected DPX1 header")
    if h[3] > h[4] or len(raw) != HEADER.size + h[3] * ROW.size:
        raise ValueError("Unexpected DPX1 row count")
    surveys = [[h[i:i + 3] for i in range(first, first + 18, 3)] for first in (30, 48)]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        order, index = divmod(i, 2 * len(cases))
        mode, case = divmod(index, len(cases))
        expected_age, expected_prefix, expected_post = cases[len(cases) - 1 - case if order else case]
        prefix, age, open_tap, close_tap = w[76:80]
        if (w[0], w[1], w[2], w[15], age, prefix) != (order, 0, expected_post, mode ^ order,
                                                     expected_age, expected_prefix):
            raise ValueError(f"Unexpected DPX1 coordinate at visit {i}")
        row = dict(order=order, visible=w[15], post=w[2], flags=w[18], prefix=prefix,
                   age=age, ri=w[20:22], mi=w[22:24], tag_errors=[w[45], w[48]],
                   payload_errors=w[26:28], sink_first=w[6:10], sink_settled=w[10:14],
                   beam=w[32:36], final_beam=w[39:42], next_beam=w[73:76], ri_edge=w[65:68],
                   stamps=dict(open=w[36], before_fill=open_tap, after_fill=close_tap,
                               midpoint=w[58], post=w[56], midpoint_successor=w[59:61], final=w[37]))
        rows.append(row)
        if row["flags"]:
            continue
        start = w[36]
        row["open_age"] = edge_age(start, w[34:36])
        row["phase"] = (2 * (elapsed(start, h[7]) % 3) + elapsed(w[55], w[54]) - 1) % 6
        row["bank_age"] = edge_age(start, w[65:67]) if w[67] else None
        row["spans"] = dict(zip(SPANS, (elapsed(open_tap, start), elapsed(close_tap, open_tap),
                                       elapsed(w[37], start), elapsed(w[37], close_tap))))
        first, last = surveys[row["visible"]][0], surveys[row["visible"]][-1]
        steps = (last[2] - first[2]) // 2
        if steps != 5:
            raise ValueError("Missing independent VI survey")
        period = [elapsed(last[0], first[1]) // steps,
                  (elapsed(last[1], first[0]) + steps - 1) // steps]
        row["vi_period"] = period
        row["line_edges_from_open"] = [
            [n * period[0] - row["open_age"][1], n * period[1] - row["open_age"][0]]
            for n in range(1, (w[75] - w[33]) // 2 + 1)
        ]
    return dict(mailbox=mailbox, complete=h[3], expected=h[4], flags=h[5], elapsed=h[6],
                clock_origin=h[7], addresses=dict(zip(
                    ("target", "victim", "sink", "source", "code", "loop", "post", "observer"), h[8:16])),
                initial_vi=h[16:30], survey=surveys, rows=rows, pairs=compare(rows))


def compare(rows):
    groups = defaultdict(list)
    for row in rows:
        if not row["flags"]:
            groups[row["age"], row["prefix"]].append(row)
    pairs = []
    for (age, prefix), group in sorted(groups.items()):
        for a in group:
            for b in group:
                vertical = a["visible"] == 0 and b["visible"] == 1 and a["post"] == b["post"]
                posted = a["post"] == 0 and b["post"] == 1 and a["visible"] == b["visible"]
                if not (vertical or posted) or a["phase"] != b["phase"] or not overlaps(a["open_age"], b["open_age"]):
                    continue
                bank = (a["bank_age"] is not None and b["bank_age"] is not None
                        and not ((a["ri_edge"][2] ^ b["ri_edge"][2]) & 0x10000)
                        and overlaps(a["bank_age"], b["bank_age"]))
                pairs.append(dict(age=age, prefix=prefix, contrast="passing-minus-empty" if vertical else "posted-minus-sham",
                                  post=b["post"], visible=b["visible"], orders=[a["order"], b["order"]],
                                  bank_overlap=bank, delta={k: b["spans"][k] - a["spans"][k] for k in SPANS}))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing ROM verdict")
    args = parser.parse_args()
    report = decode(args.capture.read_bytes())
    print(json.dumps(report, indent=2))
    mailbox = report["mailbox"]
    return int(args.check and (report["flags"] or report["complete"] != report["expected"]
                               or (mailbox is not None and mailbox["result"] != [1, 0, 0, 0])))


if __name__ == "__main__":
    raise SystemExit(main())
