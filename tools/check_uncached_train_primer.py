#!/usr/bin/env python3
"""Decode UTP1 and contrast the two first-load row witnesses."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">47I")
ROW = Struct(">30I")
PLACEMENTS = ("same-row", "same-bank", "other-bank")
CONTROLS = (("same-bank", 0), ("same-bank", 1), ("other-bank", 1))
ARMS = ([(placement, drain, stores, witness, 0)
         for placement in PLACEMENTS for drain in (0, 1) for stores in (0, 1, 5) for witness in (0, 1)]
        + [(placement, 0, 0, witness, 1) for placement, witness in CONTROLS])


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2512, "UTP1"):
            raise ValueError("Expected the #2512 UTP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated UTP1 header")
    w = HEADER.unpack_from(raw)
    keys = "magic version profile count expected stride flags elapsed code train".split()
    p = dict(zip(keys, w[:len(keys)], strict=True), primers=w[10:13], reset_train=w[13], reset_other=w[14])
    if p["profile"] not in (0, 1) or (mailbox and p["profile"] != mailbox["parameter"]):
        raise ValueError("Unexpected UTP1 profile")
    schedule = [(lead, *arm) for lead in ((384, 1024) if p["profile"] else (384,)) for arm in ARMS]
    if ((p["magic"], p["version"], p["expected"], p["stride"]) != (0x55545031, 1, 2 * len(schedule), ROW.size)
            or p["count"] > p["expected"] or len(raw) != HEADER.size + p["count"] * ROW.size):
        raise ValueError("Unexpected UTP1 layout or length")
    bus = "control h_start v_start h_sync v_sync leap ri busy".split()
    for index, name in enumerate(("saved", "quiet", "settled", "restored")):
        start = 15 + index * len(bus)
        p[name] = dict(zip(bus, w[start:start+len(bus)], strict=True))
    if mailbox:
        p["result"] = mailbox["result"]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, len(schedule))
        if visit:
            slot = len(schedule) - 1 - slot
        lead, placement, drain, stores, witness, refresh_only = schedule[slot]
        if w[:7] != (visit, lead, stores, drain, PLACEMENTS.index(placement), witness, refresh_only):
            raise ValueError(f"Unexpected UTP1 arm {index}")
        row = dict(visit=visit, lead=lead, stores=stores, drained=bool(drain), placement=placement,
                   witness="B" if witness else "A", refresh_only=bool(refresh_only), flags=w[7], edge=w[8:10], ri=w[10:12],
                   resets=w[22:24], backing=w[24:29], errors=w[29])
        keys = ("prior_edge gate train_open primer_open primer_close witness_open witness_end "
                "primer_word witness_word final_ri").split()
        row.update(zip(keys, w[12:22], strict=True))
        row["witness_count"] = delta(row["witness_end"], row["witness_open"])
        if refresh_only:
            row["rising_edge_interval"] = delta(row["edge"][1], row["prior_edge"])
        else:
            row["primer_count"] = delta(row["primer_close"], row["primer_open"])
            row["train_to_primer"] = delta(row["primer_open"], row["train_open"])
        rows.append(row)
    p["rows"] = rows
    return p


def contrasts(rows):
    groups = {}
    for row in rows:
        if row["refresh_only"]:
            continue
        key = (row["visit"], row["lead"], row["stores"], row["drained"], row["placement"])
        groups.setdefault(key, {})[row["witness"]] = row
    pairs = []
    for (visit, lead, stores, drained, placement), group in groups.items():
        if len(group) == 2:
            a, b = group["A"], group["B"]
            pairs.append(dict(visit=visit, lead=lead, stores=stores, drained=drained, placement=placement,
                              a_minus_b=a["witness_count"] - b["witness_count"],
                              a=a["witness_count"], b=b["witness_count"]))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing UTP1 capture")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    p["contrasts"] = contrasts(p["rows"])
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["flags"] or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
