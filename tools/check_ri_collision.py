#!/usr/bin/env python3
"""Decode RCS1 and match RI refill witnesses by their measured phase."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s17I")
VISIT = struct.Struct(">47I2i")
PERIOD = 2979
BANK = 0x10000
KINDS = ("refresh", "select", "cached", "no-shot")


def difference(end, start):
    return (end - start + (1 << 31)) % (1 << 32) - (1 << 31)


def phase(first, second, origin):
    half = (second - first) & 0xffffffff
    return 2 * (((first - origin) & 0xffffffff) % 3) + half - 1 if half in (1, 2) else None


def projected_edge(pre, post, anchor):
    lo, hi = -(1 << 31), (1 << 31) - 1
    previous = None
    for opened, _, closed in pre + post:
        end = difference(closed, anchor)
        slot = (abs(end) + PERIOD // 2) // PERIOD * (-1 if end < 0 else 1)
        if previous is not None and slot <= previous:
            return None
        previous = slot
        step = 1 - slot
        margin = 2 * abs(step)
        lo = max(lo, difference(opened, anchor) + step * PERIOD - margin)
        hi = min(hi, end + step * PERIOD + margin)
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated RCS1 header")
    (magic, version, profile, count, errors, duration, ri, select, ri_after, control,
     h_sync, v_sync, leap, h_start, v_start, code, shot_pc, refill_pc) = HEADER.unpack_from(raw)
    if (magic, version) != (b"RCS1", 1) or profile > 3 or len(raw) != HEADER.size + count * VISIT.size:
        raise ValueError("invalid RCS1 header")
    rows = []
    for words in VISIT.iter_unpack(raw[HEADER.size:]):
        kind, cold, flags = words[:3]
        if kind >= len(KINDS) or cold not in (0, 1):
            raise ValueError("invalid RCS1 visit kind")
        reads = [list(words[i:i + 3]) for i in range(3, 36, 3)]
        pre, post = reads[:4], reads[4:7]
        shot, refill = reads[7:9]
        confirm = reads[9:11]
        shot_first, refill_first, pre_tag, post_tag, stage, shot_gate, refill_gate, origin, goal, port, bank, offset, delay = words[36:]
        if bank not in (0, BANK):
            raise ValueError("invalid RCS1 BANK request")
        anchor = pre[-1][2]
        edge = projected_edge(pre, post, anchor) if stage == 1 else None
        age = lambda stamp: [difference(stamp, anchor) - edge[1], difference(stamp, anchor) - edge[0]]
        rows.append(dict(kind=KINDS[kind], cold=bool(cold), errors=flags, complete=stage == 1,
                         pre=pre, post=post, shot=shot, refill=refill, confirm=confirm, goal=goal,
                         origin=origin, port=port, offset=offset, delay=delay, bank=bank >> 16,
                         pre_tag=pre_tag, post_tag=post_tag, edge=edge, shot_gate=shot_gate, refill_gate=refill_gate,
                         shot_age=age(shot[0]) if edge else None, refill_age=age(refill[0]) if edge else None,
                         shot_phase=phase(shot_first, shot[0], origin) if stage else None,
                         refill_phase=phase(refill_first, refill[0], origin) if stage else None,
                         refill_duration=difference(refill[2], refill[0]),
                         bank_changed=[bool((r[1] ^ pre[-1][1]) & BANK) for r in confirm]))
    return dict(profile=profile, errors=errors, duration=duration, count=count, ri=ri, select=select,
                ri_after=ri_after, control=control, h_sync=h_sync, v_sync=v_sync, leap=leap,
                h_start=h_start, v_start=v_start, code=code, shot_pc=shot_pc, refill_pc=refill_pc,
                rows=rows)


def overlap(first, second):
    return max(first[0], second[0]) <= min(first[1], second[1])


def matched_controls(rows):
    controls = [(i, r) for i, r in enumerate(rows)
                if r["kind"] != "refresh" and r["cold"] and r["edge"] and not r["errors"]]
    matched = []
    for i, r in enumerate(rows):
        if r["kind"] != "refresh" or not r["cold"] or not r["edge"] or r["errors"]:
            continue
        peers = [dict(index=j, kind=c["kind"], bank_changed=c["bank_changed"],
                      refill_delta=r["refill_duration"] - c["refill_duration"])
                 for j, c in controls if c["bank"] == r["bank"] and c["shot_phase"] == r["shot_phase"]
                 and c["refill_phase"] == r["refill_phase"] and overlap(r["shot_age"], c["shot_age"])
                 and overlap(r["refill_age"], c["refill_age"])]
        if peers:
            matched.append(dict(index=i, age=r["refill_age"], duration=r["refill_duration"],
                                bank_changed=r["bank_changed"], controls=peers))
    return matched


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        p = decode(args.raw.read_bytes())
    except (ValueError, OSError) as exc:
        cli.exit(1, f"{exc}\n")
    matched = matched_controls(p["rows"])
    if args.json:
        p["phase_matches"] = matched
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    print(f"{p['count']} visits, mask {p['errors']:#x}, elapsed {p['duration']} Count")
    print("Row errors", dict(Counter(f"{r['errors']:#x}" for r in p["rows"] if r["errors"])))
    print("No joint BANK projection", sum(r["edge"] is None for r in p["rows"]))
    for kind in KINDS:
        rows = [r for r in p["rows"] if r["kind"] == kind and r["cold"] and r["complete"]]
        for old in (False, True):
            selected = [r for r in rows if r["bank_changed"][0] != old]
            if selected:
                d = [r["refill_duration"] for r in selected]
                print(kind, "old BANK" if old else "new BANK", len(d), f"refill {min(d)}…{max(d)} Count")
    print(f"{len(matched)} RI_REFRESH witnesses have phase-overlapping controls")
    for kind in KINDS[1:]:
        pairs = [peer for item in matched for peer in item["controls"] if peer["kind"] == kind]
        if pairs:
            deltas = [peer["refill_delta"] for peer in pairs]
            print(f"RI_REFRESH minus {kind} in {len(pairs)} pairs: {min(deltas):+}…{max(deltas):+} Count")
    for item in matched:
        if not item["bank_changed"][0]:
            print(item)
    return int(bool(p["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
