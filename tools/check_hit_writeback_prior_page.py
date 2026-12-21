#!/usr/bin/env python3
"""Decode Accu64 #2508 parameter 2 writeback history and ordered reads."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">44I")
ROW = Struct(">71I")
BUS = "control h_start v_start h_sync v_sync leap ri busy".split()
HISTORIES = ("sham", "final-only", "adjacent", "spaced-same-page", "spaced-other-page")
SCHEDULE = [(lead, history, gap, read_page)
            for lead in (384, 1536) for gap in (0, 32) for read_page in (0, 1)
            for history in range(len(HISTORIES))]


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (0, 2508, 2, "HWP1"):
            raise ValueError("Expected a #2508 parameter 2 HWP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated HWP1 header")
    header = HEADER.unpack_from(raw)
    keys = "magic version profile count expected stride flags elapsed code slot data peer".split()
    packet = dict(zip(keys, header[:len(keys)], strict=True))
    if ((packet["magic"], packet["version"], packet["profile"], packet["expected"], packet["stride"]) !=
            (0x48575031, 1, 2, 2 * len(SCHEDULE), ROW.size) or packet["count"] > packet["expected"]
            or len(raw) != HEADER.size + packet["count"] * ROW.size):
        raise ValueError("Unexpected HWP1 layout or length")
    for index, name in enumerate(("saved", "before", "after", "restored")):
        start = len(keys) + index * len(BUS)
        packet[name] = dict(zip(BUS, header[start:start + len(BUS)], strict=True))
    if mailbox:
        packet["result"] = mailbox["result"]
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, len(SCHEDULE))
        lead, history, gap, read_page = SCHEDULE[len(SCHEDULE) - 1 - slot if visit else slot]
        if words[:5] != (visit, lead, history, gap, read_page):
            raise ValueError(f"Unexpected HWP1 arm {index}")
        row = dict(visit=visit, lead=lead, history=HISTORIES[history], gap=gap,
                   read_page="displaced" if read_page else "final",
                   flags=words[5], backing_errors=words[6], pre=words[21:46], post=words[46:71])
        timing = ("edge_lo edge_hi edge_ri prior_ri final_ri gate open issue sync read_open read_close "
                  "value witness_close witness_value").split()
        row.update(zip(timing, words[7:21], strict=True))
        row.update(issue_count=delta(row["issue"], row["open"]),
                   sync_count=delta(row["sync"], row["issue"]),
                   gap_count=delta(row["read_open"], row["sync"]),
                   read_count=delta(row["read_close"], row["read_open"]))
        if row["edge_ri"] & 0x10000:
            row["opening_age"] = (delta(row["open"], row["edge_hi"]), delta(row["open"], row["edge_lo"]))
        rows.append(row)
    packet["rows"] = rows
    return packet


def contrast(rows):
    groups = {}
    for row in rows:
        group = (row["visit"], row["lead"], row["gap"], row["read_page"])
        groups.setdefault(group, {})[row["history"]] = row
    contrasts = []
    for (visit, lead, gap, read_page), group in groups.items():
        if len(group) != len(HISTORIES):
            continue
        final = group["final-only"]
        same = group["spaced-same-page"]
        other = group["spaced-other-page"]
        fields = ("issue_count", "read_count")
        contrasts.append(dict(visit=visit, lead=lead, gap=gap, read_page=read_page,
                              relative_to_final_only={name: {field: row[field] - final[field] for field in fields}
                                                      for name, row in group.items()},
                              different_minus_same_page={field: other[field] - same[field] for field in fields}))
    return contrasts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing HWP1 capture")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    report["contrasts"] = contrast(report["rows"])
    print(json.dumps(report, indent=2))
    return bool(args.check and (report["flags"] or report["count"] != report["expected"]
                                or any(row["flags"] for row in report["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
