#!/usr/bin/env python3
"""Decode Accu64 CSL1 posted instruction stores and matched cache timings."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s11I")
ROW = struct.Struct(">34I")
INDEX = ("KSEG0", "KSEG1", "other-index", "no-CACHE")
BRANCH = ("before-JR", "NOP-before-JR", "delay-slot")
ENTRY = ("word", "word-minus-4", "word-minus-32", "trampoline", "same-line-word-minus-4")
MASK = 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated CSL1 packet")
    magic, version, profile, count, errors, elapsed, ri_before, ri_after, code, wrapper, h_sync, leap = HEADER.unpack_from(raw)
    if ((magic, version) != (b"CSL1", 1) or profile > 1 or count > (756 if profile else 252)
            or len(raw) != HEADER.size + count * ROW.size):
        raise ValueError("invalid CSL1 header")
    visits = []
    for values in ROW.iter_unpack(raw[HEADER.size:]):
        group, mode, gap, cut, setup, sham, clocks, flags = values[:8]
        stamp = values[8:14]
        (executed, backing, guard, bank_lo, bank_hi, bank_word, before_target, before_entry,
         before_sentinel, after_target, after_entry, after_sentinel, stage, issue, operand,
         patch, entry, metadata, origin, goal) = values[14:]
        if (group not in (0, 1) or mode >= len(INDEX if group else BRANCH)
                or (group and cut not in (1, 2, 3)) or (not group and cut >= len(ENTRY))):
            raise ValueError("invalid CSL1 visit type")
        half = ((stamp[1] - stamp[0]) & MASK) - 1
        phase = 2 * (((stamp[0] - origin) & MASK) % 3) + half if half in (0, 1) else None
        visits.append(dict(
            group="index" if group else "JR", mode=(INDEX if group else BRANCH)[mode],
            cut=cut if group else ENTRY[cut], gap=gap, setup=setup, sham=bool(sham),
            clocks=clocks, errors=flags, stamps=stamp, executed=executed, backing=backing, guard=guard,
            bank=[bank_lo, bank_hi, bank_word], before=[before_target, before_entry, before_sentinel],
            after=[after_target, after_entry, after_sentinel], stage=stage, issue=issue, operand=operand,
            patch=patch, entry=entry, metadata=metadata, origin=origin, goal=goal, phase=phase,
        ))
    return dict(profile=profile, count=count, errors=errors, elapsed=elapsed, ri_before=ri_before,
                ri_after=ri_after, code=code, wrapper=wrapper, h_sync=h_sync, leap=leap, visits=visits)


def paired_cycles(visits):
    shams = {(v["mode"], v["cut"], v["gap"], v["setup"], v["phase"]): v
             for v in visits if v["group"] == "index" and v["sham"] and v["stage"]
             and v["phase"] is not None}
    result = []
    for v in visits:
        if v["group"] != "index" or v["sham"] or not v["stage"]:
            continue
        key = (v["mode"], v["cut"], v["gap"], v["setup"], v["phase"])
        sham = shams.get(key)
        if sham is not None:
            result.append(dict(mode=v["mode"], cut=v["cut"], gap=v["gap"], setup=v["setup"],
                               phase=v["phase"], patch=v["clocks"], sham=sham["clocks"],
                               excess=v["clocks"] - sham["clocks"]))
    return result


def summarize(packet):
    print(f"{packet['count']} visits, guest mask {packet['errors']:#x}, {packet['elapsed']} Count")
    visits = packet["visits"]
    print("Row errors", dict(Counter(f"{v['errors']:#x}" for v in visits if v["errors"])))
    phase_counts = Counter((v["goal"], v["phase"] if v["phase"] is not None else -1) for v in visits)
    print("Requested and observed phase (-1 means invalid)", sorted(phase_counts.items()))
    print("Indexed CACHE  layout gap distance mode      executed  CPU clocks")
    index = defaultdict(list)
    branch = defaultdict(list)
    for v in visits:
        if v["group"] == "index":
            if not v["sham"]:
                index[v["setup"], v["gap"], v["cut"], v["mode"]].append(v)
        else:
            branch[v["setup"], v["mode"], v["cut"]].append(v)
    for key, group in index.items():
        layout, gap, distance, mode = key
        executed = tuple(sorted({v["executed"] for v in group}))
        elapsed = [v["clocks"] for v in group]
        print(f"{layout:19} {gap} {distance} {mode:<12} {str(executed):<12} {min(elapsed)}…{max(elapsed)}")
    print("Indirect target warm mode                entry                   executed")
    for (warm, mode, entry), group in branch.items():
        print(f"{warm:20} {mode:<19} {entry:<24} {tuple(sorted({v['executed'] for v in group}))}")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (ValueError, OSError) as exc:
        cli.exit(1, f"{exc}\n")
    summarize(packet)
    if args.json:
        packet["paired_cycles"] = paired_cycles(packet["visits"])
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(bool(packet["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
