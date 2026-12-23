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
WITNESS = Struct(">12I")
REDIRECT_END = 0x4a0
PLANS = [(0, 0)] + [(words, gap) for gap in (0, 6) for words in (1, 4, 5, 6)]
SPACING_PLANS = [(0, 0)] + [(1, gap) for gap in range(7)] + [(4, gap) for gap in range(7)] + [
    (4, gap) for gap in range(6)
]
LAST_ONLY_FIRST = 15
FLOW_PLANS = [(0, 0)] + [(words, gap) for words in (1, 4) for gap in (0, 2, 3)]
METRICS = "pre_count boundary_count successor_cycles read_cycles total_cycles".split()


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def plans(packet):
    if packet["full"] >= 3:
        return FLOW_PLANS * 2
    return SPACING_PLANS if packet["full"] == 2 else PLANS


def layout(packet, plan):
    if packet["full"] >= 3:
        return "redirect" if plan >= len(FLOW_PLANS) else "sequential"
    words, _ = plans(packet)[plan]
    if not words:
        return "nop"
    if packet["full"] == 2 and plan >= LAST_ONLY_FIRST:
        return "last-only"
    return "train"


def store_pcs(packet, plan):
    words, gap = plans(packet)[plan]
    if packet["full"] >= 3:
        end = packet["entry"] + REDIRECT_END if layout(packet, plan) == "redirect" else packet["next"]
        first_three = list(range(end - 36, end - 24, 4)) if words == 4 else []
        return first_three + ([end - 4 * (gap + 1)] if words else [])
    last = packet["boundary"] - 4 * (gap + 1)
    if layout(packet, plan) == "last-only":
        return [packet["boundary"] - distance for distance in (40, 36, 32)] + [last]
    return list(range(last - 4 * (words - 1), last + 4, 4))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["status"] or mailbox["raw_magic"] != "VIF1":
            raise ValueError("Expected a VIF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VIF1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip("magic version stride expected complete flags elapsed full entry boundary next read age mask status".split(), h))
    if (p["magic"] != 0x56494631 or p["version"] != 1 or p["stride"] != ROW.size or
            p["full"] not in (0, 1, 2, 3, 4)):
        raise ValueError("Unexpected VIF1 layout")
    if mailbox is not None:
        expected = (2528, 0) if p["full"] == 4 else (2469, p["full"])
        if (mailbox["id"], mailbox["parameter"]) != expected:
            raise ValueError("Incorrect VIF1 selection")
        p["mailbox"] = mailbox
    # Older #2469 Default packets declare 72 rows, even on an incomplete run.
    legacy_default = p["full"] == 0 and p["expected"] == 72
    phases = (0, 3) if legacy_default or p["full"] == 4 else range(6)
    schedules = plans(p)
    visits = len(schedules) * 2 * len(phases)
    redirect = p["full"] >= 3
    rows_end = HEADER.size + p["complete"] * ROW.size
    if (p["expected"] != visits * 2 or p["complete"] > p["expected"] or
            len(raw) != rows_end + (p["complete"] * WITNESS.size if redirect else 0)):
        raise ValueError("Invalid VIF1 row count")
    p.update(video_saved=h[15:29], video_live=h[29:43], video_restored=h[43:57], before=h[57:69], after=h[69:81])
    p["rows"] = []
    for index, r in enumerate(ROW.iter_unpack(raw[HEADER.size:rows_end])):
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
        if redirect:
            extra = WITNESS.unpack_from(raw, rows_end + index * WITNESS.size)
            end = p["entry"] + REDIRECT_END if row["layout"] == "redirect" else p["next"]
            row.update(predecessor_pc=end - 24, branch_pc=end - 8 if row["layout"] == "redirect" else None,
                       branch_tags_before=extra[:2], branch_tags_after=extra[2:4],
                       vi_initial=extra[4:8], vi_after=extra[8:12])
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
            base = len(FLOW_PLANS) if layout(packet, plan) == "redirect" else 0
            keys = (base, 0), (base, 1), (plan, 0), (plan, 1)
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


def flow_contrasts(packet, paired):
    """Difference of the two NOP-relative effects at the same issue slots."""
    if packet["full"] < 3:
        return []
    cells = {(r["visit"], r["phase"], r["plan"], r["cold"]): r for r in packet["rows"]}
    groups = {(r["visit"], r["phase"], r["plan"]): r for r in paired}
    stride = len(FLOW_PLANS)
    out = []
    for (visit, phase, plan), seq in groups.items():
        take = groups.get((visit, phase, plan + stride))
        if not take:
            continue
        arms = [cells[visit, phase, which, cold] for which in (0, plan, stride, plan + stride) for cold in (0, 1)]
        out.append(dict(visit=visit, phase=phase, words=seq["words"], gap=seq["gap"], matched=matched(*arms),
                        difference={key: take["measures"][key]["interaction"] - seq["measures"][key]["interaction"]
                                    for key in METRICS if key in seq["measures"] and key in take["measures"]}))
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
        flow = flow_contrasts(p, paired)
        if args.json:
            print(json.dumps(dict(path=str(path), packet=p, paired=paired, last_only=last_only, flow=flow)))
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
        for words, gap in FLOW_PLANS[1:] if flow else ():
            rows = [r for r in flow if r["words"] == words and r["gap"] == gap and r["matched"]]
            print(f"  Redirect minus sequential, {words} stores, gap {gap}: "
                  f"{len(rows)} matched comparisons")
            for key in METRICS:
                values = [r["difference"][key] for r in rows if key in r["difference"]]
                if values:
                    print(f"    {key}: {min(values)}..{max(values)}")


if __name__ == "__main__":
    main()
