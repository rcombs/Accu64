#!/usr/bin/env python3
"""Decode #1596 CPU/SP and mapped DPC predecessor crossover controls."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_sp_short_packet import (
    BANK, CLOCK_KEYS, DEVICE_KEYS, HEADER, HEADER_KEYS, SP_KEYS,
    cpu_open, delta, difference, duration, fields, common_interval, retirement,
)
from scope_mailbox import decode as mailbox

ROW = Struct(">81I")
MAPPED_ROW = Struct(">85I")
CUTS = (48, 88, 92, 94, 98, 140)
ORDERS = ("cpu-last", "sp-last", "dpc-last")
MAPPED_CUTS = (88, 92, 94, 98)
GAPS = ("short", "settled")
ROLES = ("cpu-only", "sp-only", "joint")
EVENT = ("open", "offer", "last_busy", "closed")


def schedule(mapped):
    cuts, orders = (MAPPED_CUTS, ORDERS) if mapped else (CUTS, ORDERS[:2])
    rows = [(cut, role, 0, order, gap)
            for cut in cuts for gap in GAPS for order in orders for role in ROLES]
    return rows + [(cut, role, 22, order, gap)
                   for cut in (92, 94) for gap in GAPS for order in orders for role in ROLES[1:]]


def decode(data):
    if data[:4] == b"ASMB":
        receipt, data = mailbox(data)
        if receipt["status"] or receipt["id"] != 1596 or receipt["parameter"] not in (3, 4):
            raise ValueError("Expected the #1596 predecessor mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SPW1 header")
    magic, *head = HEADER.unpack_from(data)
    report = fields(HEADER_KEYS, head[:27])
    mapped = magic == b"SPW2"
    plan = schedule(mapped)
    stride = MAPPED_ROW if mapped else ROW
    if ((not mapped and magic != b"SPW1") or report["version"] != 1 or report["stride"] != stride.size or
            report["expected"] != 2 * len(plan) or report["complete"] > report["expected"] or
            len(data) != HEADER.size + report["complete"] * stride.size):
        raise ValueError("Invalid previous-client packet shape")
    report["magic"] = magic.decode()
    report["sha256"] = sha256(data).hexdigest()
    report["devices"] = [fields(DEVICE_KEYS, head[27:34]), fields(DEVICE_KEYS, head[34:41])]
    report["source"] = 0x722840
    report["prior"] = 0x722880
    rows = []
    for index, raw in enumerate(stride.iter_unpack(data[HEADER.size:])):
        visit, place, _, slots, mode, cache, flags, ri_before, ri_after = raw[:9]
        _, role, tap, word, lo, hi, ri_lo, ri_hi = raw[58:66]
        order, gap, tag0, tag1 = raw[69:73]
        pass_id, arm = divmod(index, len(plan))
        if (visit != pass_id or (slots, ROLES[role], tap, ORDERS[order], GAPS[gap]) !=
                plan[~arm if visit else arm] or (place, cache) != (1, 1)):
            raise ValueError(f"Unexpected previous-client selectors at {index}")
        clock = fields(CLOCK_KEYS, raw[30:54])
        first, last = (fields(EVENT, raw[i:i + 4]) for i in (73, 77))
        row = dict(index=index, visit=visit, slots=slots, role=ROLES[role], order=ORDERS[order],
                   gap=GAPS[gap], mode=mode, tap=tap, word=word, flags=flags, ri_before=ri_before,
                   ri_after=ri_after, bank_words=[ri_lo, ri_hi], bank_edge=[lo, hi],
                   before=fields(SP_KEYS, raw[9:15]), after=fields(SP_KEYS, raw[15:21]), pending=raw[21],
                   ack=raw[22], mi=raw[23:25], polls=raw[25], dpc=raw[26:30], clock=clock,
                   prime=fields(("lo", "hi", "source", "demand"), raw[54:58]),
                   precursor_data=[tag0, tag1], first=first, last=last)
        if mapped:
            row["middle"] = fields(EVENT, raw[81:85])
        if not flags:
            row["launch"] = [delta(clock["release_lo"], hi), delta(clock["release_hi"], lo)]
            row["opening"] = cpu_open(row)
            row["idle_gap"] = [delta(clock["release_lo"], last["closed"]),
                               delta(clock["release_hi"], last["last_busy"])]
            row["elapsed_since_first"] = [delta(clock["release_lo"], first["closed"]),
                                          delta(clock["release_hi"], first["last_busy"])]
        rows.append(row)
    report["rows"] = rows
    return report


def pair(a, b):
    return dict(rows=[a["index"], b["index"]], cpu_count=duration(a) - duration(b),
                sp_polls=a["polls"] - b["polls"], irq_count=difference(retirement(a), retirement(b)),
                words=[a["word"], b["word"]], refresh=a["bank_words"] == b["bank_words"] and
                    (a["ri_after"] ^ b["ri_after"]) & BANK == 0,
                launch=common_interval(a["launch"], b["launch"]), opening=common_interval(a["opening"], b["opening"]),
                idle_gap=common_interval(a["idle_gap"], b["idle_gap"]))


def matched(p):
    return all(p[key] for key in ("refresh", "launch", "opening", "idle_gap"))


def comparisons(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        if not row["flags"]:
            groups[row["visit"], row["slots"], row["gap"], row["tap"]][row["order"], row["role"]] = row
    result = []
    for (visit, slots, gap, tap), group in sorted(groups.items()):
        cell = dict(visit=visit, slots=slots, gap=gap, tap=tap)
        for challenger in ORDERS[1:]:
            for side in ("sp-only", "cpu-only"):
                needed = [(order, role) for order in (ORDERS[0], challenger) for role in ("joint", side)]
                if any(k not in group for k in needed):
                    continue
                cpu_joint, cpu_solo, other_joint, other_solo = (group[k] for k in needed)
                cpu_last, other_last = pair(cpu_joint, cpu_solo), pair(other_joint, other_solo)
                joint = pair(other_joint, cpu_joint)
                cell.setdefault(challenger, {})[side] = dict(
                    cpu_last=cpu_last, other_last=other_last, joint=joint,
                    matched=all(map(matched, (cpu_last, other_last, joint))),
                    cpu_order_interaction=other_last["cpu_count"] - cpu_last["cpu_count"],
                    sp_order_interaction=other_last["sp_polls"] - cpu_last["sp_polls"])
        result.append(cell)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    reports = [decode(p.read_bytes()) for p in args.packets]
    for report in reports:
        report["signed"] = comparisons(report)
    print(json.dumps(reports[0] if len(reports) == 1 else reports, indent=2))
    return int(args.check and any(r["flags"] or r["complete"] != r["expected"] for r in reports))


if __name__ == "__main__":
    raise SystemExit(main())
