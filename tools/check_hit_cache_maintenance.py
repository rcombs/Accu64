#!/usr/bin/env python3
"""Decode Accu64 #2508 hit-cache maintenance timing and state."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">46I")
ROW = Struct(">71I")
SHAPES = (
    "d-invalid-one", "d-clean-one", "d-mismatch-one", "d-dirty-one",
    "d-invalid-train", "d-clean-train", "d-mismatch-train",
    "d-one-late", "d-adjacent", "d-spaced", "i-invalid", "i-mismatched", "i-matched",
)
COMPACT = (0, 2, 3, 8, 9, 11, 12)
LEADS = (384, 1536)
BUS = "control h_start v_start h_sync v_sync leap ri busy".split()


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2508, "HCM1"):
            raise ValueError("Expected the #2508 HCM1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated HCM1 header")
    header = HEADER.unpack_from(raw)
    keys = "magic version profile count expected stride flags elapsed code slot data peer text alt"
    packet = dict(zip(keys.split(), header))
    profile = packet["profile"]
    if profile not in (0, 1) or (mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected HCM1 profile")
    shapes = range(len(SHAPES)) if profile else COMPACT
    leads = LEADS if profile else LEADS[:1]
    schedule = [(lead, shape, active) for lead in leads for shape in shapes for active in (0, 1)]
    if ((packet["magic"], packet["version"], packet["expected"], packet["stride"]) !=
            (0x48434d31, 1, len(schedule) * 2, ROW.size) or packet["count"] > packet["expected"]
            or len(raw) != HEADER.size + packet["count"] * ROW.size):
        raise ValueError("Unexpected HCM1 layout or length")
    for i, name in enumerate(("saved", "before", "after", "restored")):
        packet[name] = dict(zip(BUS, header[14 + 8*i:22 + 8*i], strict=True))
    if mailbox:
        packet["result"] = mailbox["result"]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, len(schedule))
        if visit:
            slot = len(schedule) - 1 - slot
        lead, shape, active = schedule[slot]
        if w[:4] != (visit, lead, shape, active):
            raise ValueError(f"Unexpected HCM1 arm {index}")
        row = dict(visit=visit, lead=lead, shape=SHAPES[shape], active=bool(active),
                   flags=w[4], backing_errors=w[5], edge=w[6:9], pre=w[21:46], post=w[46:71])
        row.update(zip(("prior_ri final_ri gate open issue sync ordered value "
                        "next_lo next_hi next_value next_tag").split(), w[9:21], strict=True))
        row.update(loop=delta(row["issue"], row["open"]), sync_tail=delta(row["sync"], row["issue"]),
                   read_tail=delta(row["ordered"], row["sync"]), whole=delta(row["ordered"], row["open"]))
        if row["edge"][2] & 0x10000:
            row["opening_age"] = (delta(row["open"], row["edge"][1]), delta(row["open"], row["edge"][0]))
        if shape >= SHAPES.index("i-invalid"):
            row["successor"] = delta(row["next_hi"], row["next_lo"])
        rows.append(row)
    packet["rows"] = rows
    return packet


def contrast(rows):
    pairs = {}
    for r in rows:
        pairs.setdefault((r["visit"], r["lead"], r["shape"]), {})[r["active"]] = r
    out = []
    for (visit, lead, shape), modes in pairs.items():
        if len(modes) != 2:
            continue
        active, sham = modes[True], modes[False]
        counts = ("loop", "sync_tail", "read_tail", "whole", "successor")
        out.append(dict(visit=visit, lead=lead, shape=shape,
                        delta={key: active[key] - sham[key] for key in counts if key in active}))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing HCM1 capture")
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
