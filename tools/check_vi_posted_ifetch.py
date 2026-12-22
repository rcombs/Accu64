#!/usr/bin/env python3
"""Decode VIF1 timing and pair successor refill against exact NOP controls."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">81I")
ROW = Struct(">35I")
PLANS = [(0, 0)] + [(words, gap) for gap in (0, 6) for words in (1, 4, 5, 6)]
SPACING_PLANS = [(0, 0)] + [(1, gap) for gap in range(7)] + [(4, gap) for gap in range(7)] + [
    (4, gap) for gap in range(6)
]
LAST_ONLY_FIRST = 15
METRICS = "pre_count boundary_count successor_cycles read_cycles total_cycles".split()


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def plans(packet):
    return SPACING_PLANS if packet["full"] == 2 else PLANS


def layout(packet, plan):
    words, _ = plans(packet)[plan]
    if not words:
        return "nop"
    if packet["full"] == 2 and plan >= LAST_ONLY_FIRST:
        return "last-only"
    return "train"


def store_pcs(packet, plan):
    words, gap = plans(packet)[plan]
    last = packet["boundary"] - 4 * (gap + 1)
    if layout(packet, plan) == "last-only":
        return [packet["boundary"] - distance for distance in (40, 36, 32)] + [last]
    return list(range(last - 4 * (words - 1), last + 4, 4))


def decode(raw):
    full = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2469, 0, "VIF1"):
            raise ValueError("Expected the #2469 VIF1 mailbox")
        full = mailbox["parameter"]
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VIF1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip("magic version stride expected complete flags elapsed full entry boundary next read age mask status".split(), h))
    if (p["magic"] != 0x56494631 or p["version"] != 1 or p["stride"] != ROW.size or
            p["full"] not in (0, 1, 2) or (full is not None and full != p["full"])):
        raise ValueError("Unexpected VIF1 layout")
    phases = range(6) if p["full"] else (0, 3)
    schedules = plans(p)
    visits = len(schedules) * 2 * len(phases)
    if p["expected"] != visits * 2 or p["complete"] > p["expected"] or len(raw) != HEADER.size + p["complete"] * ROW.size:
        raise ValueError("Invalid VIF1 row count")
    p.update(video_saved=h[15:29], video_live=h[29:43], video_restored=h[43:57], before=h[57:69], after=h[69:81])
    p["rows"] = []
    for index, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, cell = divmod(index, visits)
        if visit:
            cell = visits - cell - 1
        plan, sample = divmod(cell, 2 * len(phases))
        phase, cold = phases[sample // 2], sample % 2
        if r[:5] != (visit, plan, *schedules[plan], cold) or r[10] != phase:
            raise ValueError(f"Unexpected VIF1 visit at row {index}")
        row = dict(zip("visit plan words gap cold flags mi_before mi_after cause_before cause_after phase invalidate".split(), r))
        c = r[18:28]
        halves = tuple(delta(c[i+1], c[i]) - 1 for i in (0, 4, 7))
        clock_valid = (all(half in (0, 1) for half in halves)
                       and tuple(delta(c[i+2], c[i]) for i in (0, 4, 7)) == (4, 3, 3))
        successor = 2 * delta(c[4], c[2]) + halves[1] - halves[0] if clock_valid else None
        read = 2 * delta(c[7], c[6]) + halves[2] - halves[1] if clock_valid else None
        row.update(ri=r[12:16], beam=r[16:18], stamps=c, pre_tags=r[28:31], post_tags=r[31:34], control=r[34],
                   layout=layout(p, plan), store_pcs=store_pcs(p, plan),
                   age=(delta(c[2], r[13]), delta(c[2], r[12])) if r[12] or r[13] else None,
                   clock_valid=clock_valid, pre_count=delta(c[3], c[2]), boundary_count=delta(c[4], c[3]),
                   successor_cycles=successor, read_cycles=read,
                   total_cycles=successor + 6 + read if clock_valid else None)
        p["rows"].append(row)
    return p


def matched(*rows):
    return (all(r["age"] is not None and r["phase"] == rows[0]["phase"] and r["ri"][2] == rows[0]["ri"][2] for r in rows)
            and max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def contrasts(packet):
    cells = defaultdict(dict)
    for row in packet["rows"]:
        cells[row["visit"], row["phase"]][row["plan"], row["cold"]] = row
    out = []
    for (visit, phase), group in cells.items():
        for plan, (words, gap) in enumerate(plans(packet)):
            keys = (0, 0), (0, 1), (plan, 0), (plan, 1)
            if any(key not in group for key in keys):
                continue
            n, nc, h, c = arms = [group[key] for key in keys]
            measures = {}
            for key in METRICS:
                if any(r[key] is None for r in arms):
                    continue
                refill = c[key] - h[key]
                measures[key] = dict(cold_minus_hot=refill, hot_minus_nop=h[key] - n[key],
                                     cold_minus_nop=c[key] - nc[key], interaction=refill - (nc[key] - n[key]))
            out.append(dict(visit=visit, phase=phase, plan=plan, words=words, gap=gap, layout=layout(packet, plan),
                            matched=matched(*arms), measures=measures))
    return out


def last_only_contrasts(packet):
    """Compare the same fourth SW PC with the earlier stores in different slots."""
    if packet["full"] != 2:
        return []
    groups = defaultdict(dict)
    for row in packet["rows"]:
        if row["words"] == 4:
            groups[row["visit"], row["phase"], row["gap"], row["cold"]][row["layout"]] = row
    out = []
    for (visit, phase, gap, cold), group in sorted(groups.items()):
        if len(group) != 2:
            continue
        train, last = group["train"], group["last-only"]
        out.append(dict(visit=visit, phase=phase, gap=gap, cold=cold, matched=matched(train, last),
                        last_pc=last["store_pcs"][-1],
                        difference={key: last[key] - train[key] for key in METRICS
                                    if last[key] is not None and train[key] is not None}))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        p = decode(path.read_bytes())
        paired = contrasts(p)
        last_only = last_only_contrasts(p)
        if args.json:
            print(json.dumps(dict(path=str(path), packet=p, paired=paired, last_only=last_only)))
            continue
        print(f"{path}: {p['complete']}/{p['expected']} visits, flags {p['flags']:#x}")
        for plan, (words, gap) in enumerate(plans(p)):
            rows = [x for x in paired if x["plan"] == plan]
            print(f"  {words} stores, gap {gap}, {layout(p, plan)}, matches {sum(x['matched'] for x in rows)}/{len(rows)}")
            for key in METRICS:
                results = [x["measures"][key] for x in rows if key in x["measures"]]
                bands = {k: (min(r[k] for r in results), max(r[k] for r in results))
                         for k in results[0]} if results else {}
                print(f"    {key}: {bands}")
        for gap in range(6) if last_only else ():
            for cold in (0, 1):
                rows = [r["difference"] for r in last_only if r["gap"] == gap and r["cold"] == cold and r["matched"]]
                values = [r["successor_cycles"] for r in rows if "successor_cycles" in r]
                if values:
                    print(f"  Last-only minus train, gap {gap}, {'cold' if cold else 'hot'}: "
                          f"{min(values)}..{max(values)} successor clocks over {len(values)} matched pairs")


if __name__ == "__main__":
    main()
