#!/usr/bin/env python3
"""Decode HWF1 writeback, sequential fetch and delayed page probes."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">44I")
PHASE_ORIGIN = Struct(">I")
ROW = Struct(">38I")
AGES = (384, 1536)
OPERATIONS = ("nop", "clean", "dirty")
PROBES = ("immediate-D", "late-I", "late-D", "forced-D-then-I", "forced-D-then-D")
MASK = (1 << 32) - 1


def schedules():
    return ([(bank, slot, op, cold, probe, 0)
             for bank in range(2) for slot in (20, 24, 28) for op in OPERATIONS
             for cold in range(2) for probe in PROBES[:3]]
            + [(bank, 24, "nop", cold, probe, 0)
               for bank in range(2) for cold in range(2) for probe in PROBES[3:]]
            + [(bank, 24, op, cold, PROBES[0], 1)
               for bank in range(2) for op in OPERATIONS for cold in range(2)])


def elapsed(end, start):
    return (end - start) & MASK


def clocks(start, end):
    a, b = elapsed(start[1], start[0]), elapsed(end[1], end[0])
    if a in (1, 2) and b in (1, 2) and elapsed(start[2], start[0]) == 4 and elapsed(end[2], end[0]) == 3:
        return 2 * elapsed(end[0], start[2]) + b - a
    return None


def first_to_read(first, read, close):
    probe = clocks(read, close)
    if probe is None:
        return None
    return 2 * elapsed(read[2], first[0]) + elapsed(read[1], read[0]) - elapsed(first[1], first[0]) + probe


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated HWF1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, expected, stride, flags, ticks = h[:8]
    if magic != 0x48574631 or version not in (1, 2) or stride != ROW.size or profile not in (0, 3):
        raise ValueError("Unexpected HWF1 header")
    header_bytes = HEADER.size + (PHASE_ORIGIN.size if version == 2 else 0)
    if mailbox:
        wanted = (2508, 3) if profile else (2531, 0)
        if mailbox["status"] or (mailbox["id"], mailbox["parameter"]) != wanted:
            raise ValueError("Incorrect HWF1 selection")
    plans = schedules()
    arm_ids = [i for i, (_, slot, _, _, probe, _) in enumerate(plans)
               if profile or (probe in PROBES[:3] and (slot != 20 or probe == PROBES[0]))]
    cells = [(age, phase, arm) for age in (AGES if profile else AGES[:1])
             for arm in arm_ids for phase in ((0, 2, 4) if profile else (0,))]
    if expected != 2 * len(cells) or count > expected or len(data) != header_bytes + count * ROW.size:
        raise ValueError("Incorrect HWF1 row count")
    origin = PHASE_ORIGIN.unpack_from(data, HEADER.size)[0] if version == 2 else None
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[header_bytes:])):
        visit, age, phase, arm, state, errors = w[:6]
        side, pos = divmod(index, len(cells))
        if visit != side or (age, phase, arm) != cells[-1-pos if side else pos]:
            raise ValueError(f"Incorrect HWF1 arm at row {index}")
        bank, slot, op, cold, probe, train = plans[arm]
        opening, first, read, close = w[12:15], w[16:19], w[19:22], w[22:25]
        follower = clocks(opening, first)
        tail = first_to_read(first, read, close)
        rows.append(dict(visit=visit, age=age, phase=phase, arm=arm, flags=state, errors=errors,
                         bank=bank, slot=slot, operation=op, cold=cold, probe=probe, train=train,
                         ri=w[6:11], backing=w[11], open=opening, pre=w[15], first=first, read=read,
                         close=close, value=w[25], tags_pre=w[26:32], tags_post=w[32:38],
                         aperture=[elapsed(opening[2], w[7]), elapsed(opening[2], w[6])],
                         pre_count=elapsed(w[15], opening[2]), follower=follower, ordered=clocks(read, close),
                         total=follower + tail if follower is not None and tail is not None else None))
    return dict(version=version, phase_origin=origin, profile=profile, count=count, expected=expected, flags=flags, ticks=ticks,
                sha256=sha256(data).hexdigest(), mailbox=mailbox, code=h[8], follow=h[9], local=h[10], remote=h[11],
                saved=h[12:20], before=h[20:28], after=h[28:36], restored=h[36:44], rows=rows)


def intersection(rows):
    if any(r["flags"] or r["ri"][2] != rows[0]["ri"][2] for r in rows):
        return None
    lo = max(r["aperture"][0] for r in rows)
    hi = min(r["aperture"][1] for r in rows)
    return [lo, hi] if lo <= hi else None


def comparisons(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        key = tuple(row[k] for k in ("visit", "age", "phase", "bank", "slot", "probe", "train"))
        groups[key][row["operation"], row["cold"]] = row
    entries = []
    for key, group in groups.items():
        for control, active in (("nop", "clean"), ("nop", "dirty"), ("clean", "dirty")):
            keys = (control, 0), (control, 1), (active, 0), (active, 1)
            if any(k not in group for k in keys):
                continue
            a, b, c, d = (group[k] for k in keys)
            out = dict(zip(("visit", "age", "phase", "bank", "slot", "probe", "train"), key))
            out.update(control=control, operation=active, aperture=intersection([a, b, c, d]))
            for metric in ("pre_count", "follower", "ordered", "total"):
                if all(r[metric] is not None for r in (a, b, c, d)):
                    hot, cold = c[metric] - a[metric], d[metric] - b[metric]
                    out[metric] = dict(hot=hot, cold=cold, interaction=cold-hot)
            entries.append(out)
    return entries


def check(packet, paired):
    if (packet["flags"] or packet["count"] != packet["expected"] or any(r["flags"] for r in packet["rows"]) or
            any(r["aperture"] is None for r in paired)):
        raise ValueError("Incomplete or failing HWF1 sample")
    origin = packet["phase_origin"]
    if origin is not None and any(2 * (elapsed(r["open"][2], origin) % 3) + elapsed(r["open"][1], r["open"][0]) - 1
                                  != r["phase"] for r in packet["rows"]):
        raise ValueError("Opening stamp does not match the guarded phase")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        signed = lambda word: (word ^ 0x80000000) - 0x80000000
        if kind != 8 or not signed(lo) <= signed(value) <= signed(hi):
            raise ValueError("Failing HWF1 guest verdict")


def summary(packet):
    grouped = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"]:
            grouped[tuple(row[k] for k in ("bank", "slot", "operation", "cold", "probe", "train"))].append(row)
    for key, rows in sorted(grouped.items()):
        metrics = [(min(values), max(values)) for name in ("pre_count", "follower", "ordered", "total")
                   if (values := [r[name] for r in rows if r[name] is not None])]
        print(*key, len(rows), *metrics)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        pairs = comparisons(p)
        if args.check:
            check(p, pairs)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(dict(packet=p, paired=pairs), indent=2))
    else:
        print(f"{args.packet}: {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, "
              f"matched {sum(r['aperture'] is not None for r in pairs)}/{len(pairs)}")
        summary(p)


if __name__ == "__main__":
    main()
