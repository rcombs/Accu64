#!/usr/bin/env python3
"""Decode DVR1 fixed-PC dirty-victim and SP lead comparisons."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER, ROWS = Struct(">32I"), (Struct(">29I"), Struct(">30I"))
ARMS = ("mi-version", "warm-load", "demand-prefix", "sp-cursor", "sp-cursor-open")
FIELDS = """lead requested arm dirty flags edge_lo edge_hi ri pre_tag post_tag offer_lo offer_hi
            open0 open1 open2 issue read_open close0 close1 close2 demand_word value phase clocks
            end_ri end_dram end_status drain_lo drain_hi""".split()


def elapsed(end, start):
    return (end - start) & 0xffffffff


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 2680 or mailbox["status"]:
            raise ValueError("expected a DVR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("short DVR1 header")
    (magic, version, stride, profile, count, expected, flags, duration, origin, demand_pc, successor_pc,
     victim, demand, source, local, size, *bus) = HEADER.unpack_from(data)
    if (magic, demand_pc, successor_pc) != (0x44565231, 0x801a6380, 0x801a6428) or version not in (1, 2, 3):
        raise ValueError("unexpected DVR1 layout or PCs")
    if profile not in (3, 4, 5, 6, 7):
        raise ValueError("unexpected DVR1 profile")
    row_format = ROWS[version >= 2]
    fields = FIELDS.copy()
    if version >= 2:
        fields.insert(fields.index("end_ri"), "start_dram")
    compact = (0, 40, 45) if version >= 3 else (0, 40)
    leads = (*range(12 if version >= 2 else 20, 64), 0, 80, 112, 160) if profile != 5 else compact
    phases = (1, 3, 5) if version >= 2 else (0, 2, 4)
    cases = list(product(phases if profile != 5 else phases[:1], leads,
                         range(len(ARMS) if version >= 2 else len(ARMS) - 1), (0, 1)))
    if profile in (4, 7):
        cases.reverse()
    if (stride != row_format.size or expected != len(cases) or count > expected or len(data) != HEADER.size + count * stride
            or (mailbox and profile != mailbox["parameter"])):
        raise ValueError("wrong DVR1 schedule size")
    rows = []
    for index, words in enumerate(row_format.iter_unpack(data[HEADER.size:])):
        r = dict(zip(fields, words, strict=True))
        if tuple(r[k] for k in ("requested", "lead", "arm", "dirty")) != cases[index]:
            raise ValueError(f"unexpected DVR1 arm at row {index}")
        r.update(index=index, arm=ARMS[r["arm"]])
        if r["clocks"]:
            r["opening"] = [elapsed(r["open2"], r[k]) for k in ("edge_hi", "edge_lo")]
            r["offer_to_demand"] = [elapsed(r["open2"], r[k]) for k in ("offer_hi", "offer_lo")]
            r["issue_count"] = elapsed(r["issue"], r["open2"])
            r["service_count"] = elapsed(r["close0"], r["read_open"]) if r["arm"] != "demand-prefix" else None
            if r["arm"] == "sp-cursor":
                r["cursor"] = r["value"] - source
            elif r["arm"] == "sp-cursor-open":
                r["cursor"] = r["demand_word"] - source
        rows.append(r)
    return dict(magic="DVR1", profile=profile, count=count, expected=expected, flags=flags, elapsed=duration,
                origin=origin, demand_pc=demand_pc, successor_pc=successor_pc, victim=victim, demand=demand,
                source=source, local=local, size=size, bus=bus, mailbox=mailbox, rows=rows)


def pairs(rows):
    groups = defaultdict(dict)
    for row in rows:
        if row["clocks"]:
            groups[row["requested"], row["lead"], row["arm"]][row["dirty"]] = row
    for (requested, lead, arm), group in sorted(groups.items()):
        if len(group) != 2:
            continue
        clean, dirty = group[0], group[1]

        def overlap(key):
            a, b = clean[key], dirty[key]
            return max(a[0], b[0]) <= min(a[1], b[1])

        yield dict(requested=requested, lead=lead, arm=arm, clean=clean["index"], dirty=dirty["index"],
                   matched=(clean["phase"] == dirty["phase"] and clean["ri"] == dirty["ri"]
                            and overlap("opening") and overlap("offer_to_demand")),
                   clocks=dirty["clocks"] - clean["clocks"], demand_count=dirty["issue_count"] - clean["issue_count"],
                   service_count=None if clean["service_count"] is None else dirty["service_count"] - clean["service_count"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["pairs"] = list(pairs(p["rows"]))
        print(json.dumps(p))
        mailbox = p["mailbox"]
        if args.check and (p["flags"] or p["count"] != p["expected"] or
                           (mailbox and not passing_result(mailbox["result"]))):
            raise ValueError(f"DVR1 flags {p['flags']:#x}, completed {p['count']}/{p['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
