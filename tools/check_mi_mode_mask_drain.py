#!/usr/bin/env python3
"""Read Accu64 MMD1 MODE/MASK timing packets and summarize matched contrasts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s46I")
ROW = struct.Struct(">2H8B19I")
SCOUT_ROW = struct.Struct(">2H8B23I")
READS = ("VERSION", "MASK", "MODE", "issue-only", "Cause")
ROUTES = ("MASK", "MODE", "MODE first", "MASK first", "alternating MODE first", "alternating MASK first")
DRAINS, GAPS = 4, 100


def count(first, last):
    return (last - first) & 0xffffffff


def decode(packet):
    if len(packet) < HEADER.size:
        raise ValueError("truncated MMD1 header")
    (magic, stride, profile, expected, samples, errors, code, issue_pc, read_pc, origin, mode, mask,
     pending, cause, version, final_mode, final_mask, final_pending, final_cause, *video) = HEADER.unpack_from(packet)
    if magic != b"MMD1" or stride not in (ROW.size, SCOUT_ROW.size) or len(packet) != HEADER.size + samples * stride:
        raise ValueError("invalid MMD1 magic, row count or length")

    rows = []
    for i in range(samples):
        layout = SCOUT_ROW if stride == SCOUT_ROW.size else ROW
        (cell, modes, order, phase, close, words, gap, live, delay, flags, *tail) = layout.unpack_from(
            packet, HEADER.size + i * stride)
        if layout == SCOUT_ROW:
            flags, *tail = tail
        edge_lo, edge_hi, ri, ri_end, *tail = tail
        c = tail[:10]
        value, mode_after, mask_after, pending_after, cause_after, *_ = tail[10:]
        issue = 2 * count(c[2], c[3]) + count(c[3], c[4]) - count(c[0], c[1])
        drain = 2 * count(c[5], c[6]) + count(c[6], c[7]) - count(c[3], c[4])
        if cell < DRAINS:
            route = "dry"
        elif cell < GAPS:
            route = ROUTES[((cell - DRAINS) // DRAINS) % len(ROUTES)]
        elif close != 4:
            route = ROUTES[2 + ((cell - GAPS) // DRAINS) % 2]
        else:
            first_cause = 148 if layout == SCOUT_ROW else 164
            route = ("lone MASK", "MASK", "MODE first", "MODE before final MASK", "alternating")[
                ((cell - first_cause) // 2) % 5]
        rows.append(dict(cell=cell, modes=modes, order=order, phase=phase, close=READS[close], words=words,
                         gap=gap, live=bool(live), delay=delay, flags=flags, route=route, value=value,
                         issue=issue, drain=drain, total=issue + 6 + drain, sync_count=count(c[8], c[9]),
                         mode=mode_after, mask=mask_after, pending=pending_after, cause=cause_after,
                         ri=ri, ri_end=ri_end, age=[count(edge_hi, c[2]), count(edge_lo, c[2])],
                         edge=[edge_lo, edge_hi], stamps=c))
    return dict(profile=profile, expected=expected, samples=samples, errors=errors, pcs=[code, issue_pc, read_pc],
                origin=origin, state=[mode, mask, pending, cause], restored=[final_mode, final_mask,
                final_pending, final_cause], version=version, video=[video[:14], video[14:]], rows=rows)


def matched(a, b):
    return (a["phase"] == b["phase"] and a["ri"] == b["ri"] and
            max(a["age"][0], b["age"][0]) <= min(a["age"][1], b["age"][1]))


def bounds(values):
    return {key: [min(samples), max(samples)] for key, samples in values.items()}


def summarize(reports):
    absolute, excess, contrasts, ip2 = defaultdict(list), defaultdict(list), defaultdict(list), defaultdict(set)
    unmatched = 0
    labels = ("issue", "drain", "total")
    for report in reports:
        rows = {(r["order"], r["phase"], r["cell"]): r for r in report["rows"]}
        for (order, phase, cell), r in rows.items():
            name = f'{r["words"]} {r["route"]} gap={r["gap"]} {r["close"]}'
            if r["close"] == "Cause":
                if r["live"]:
                    ip2[f'{name} +{r["delay"]} phase={phase}'].add(bool(r["value"] & 0x400))
                continue
            control = rows.get((order, phase, READS.index(r["close"])))
            if not control or not matched(r, control):
                unmatched += 1
            for k in labels:
                absolute[f"{name} {k}"].append(r[k])
                if control and matched(r, control):
                    excess[f"{name} {k}"].append(r[k] - control[k])
            if r["route"] in ("MODE first", "alternating MODE first"):
                peer = rows.get((order, phase, cell + DRAINS))
                if not peer or not matched(r, peer):
                    unmatched += 1
                    continue
                for k in labels:
                    contrasts[f'{name} minus {peer["route"]} {k}'].append(r[k] - peer[k])
            if r["gap"]:
                route = ROUTES.index(r["route"])
                adjacent = DRAINS + 2 * len(ROUTES) * DRAINS + route * DRAINS + READS.index(r["close"])
                peer = rows.get((order, phase, adjacent))
                if not peer or not matched(r, peer):
                    unmatched += 1
                    continue
                for k in labels:
                    contrasts[f"{name} minus adjacent {k}"].append(r[k] - peer[k])
    return dict(absolute=bounds(absolute), excess=bounds(excess), contrasts=bounds(contrasts),
                cause={name: sorted(values) for name, values in ip2.items()}, unmatched=unmatched)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--rows", action="store_true", help="include raw rows in addition to the timing summary")
    args = parser.parse_args()
    try:
        reports = [decode(path.read_bytes()) for path in args.packets]
    except (ValueError, OSError, IndexError) as exc:
        parser.exit(1, f"{exc}\n")
    summary = summarize(reports)
    if not args.rows:
        for report in reports:
            del report["rows"]
    print(json.dumps(dict(reports=reports, **summary), indent=2, sort_keys=True))
    return int(any(r["errors"] or r["expected"] != r["samples"] for r in reports))


if __name__ == "__main__":
    raise SystemExit(main())
