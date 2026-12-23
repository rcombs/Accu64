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
ENTRY = ("word", "word-minus-4", "word-minus-32", "trampoline", "same-line-word-minus-4",
         "word-minus-8", "word-minus-12")
GROUP = {0: "JR", 1: "index", 4: "overlap", 8: "pair"}
STIMULUS = ("patch", "sham", "no-store")
GAPS = (0, 1, 4, 8, 16, 32)
MAX_VISITS = (372, 756, 876, 816, 816)
MASK = 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated CSL1 packet")
    magic, version, profile, count, errors, elapsed, ri_before, ri_after, code, wrapper, h_sync, leap = HEADER.unpack_from(raw)
    if ((magic, version) != (b"CSL1", 1) or profile >= len(MAX_VISITS) or count > MAX_VISITS[profile]
            or len(raw) != HEADER.size + count * ROW.size):
        raise ValueError("invalid CSL1 header")
    visits = []
    for values in ROW.iter_unpack(raw[HEADER.size:]):
        group, mode, gap, cut, setup, store, clocks, flags = values[:8]
        stamp = values[8:14]
        (executed, backing, guard, bank_lo, bank_hi, bank_word, before_target, before_entry,
         before_sentinel, after_target, after_entry, after_sentinel, stage, issue, operand,
         patch, entry, metadata, origin, goal) = values[14:]
        if (group not in GROUP or mode >= len(INDEX if group else BRANCH)
                or (group == 0 and (cut >= len(ENTRY) or store))
                or (group == 1 and (cut not in (1, 2, 3) or store > 1))
                or (group == 8 and (cut not in (1, 2) or gap not in (0, 8)
                                    or store > 1 or setup not in (2, 3, 4, 5)))
                or (group == 4 and (cut not in (1, 2) or gap not in GAPS or store > 2 or (store == 2 and gap)))):
            raise ValueError("invalid CSL1 visit type")
        half = ((stamp[1] - stamp[0]) & MASK) - 1
        phase = 2 * (((stamp[0] - origin) & MASK) % 3) + half if half in (0, 1) else None
        visits.append(dict(
            group=GROUP[group], mode=(INDEX if group else BRANCH)[mode],
            cut=cut if group else ENTRY[cut], gap=gap, setup=setup,
            sham=store == 1, store=STIMULUS[store],
            clocks=clocks, errors=flags, stamps=stamp, executed=executed, backing=backing, guard=guard,
            bank=[bank_lo, bank_hi, bank_word], before=[before_target, before_entry, before_sentinel],
            after=[after_target, after_entry, after_sentinel], stage=stage, issue=issue, operand=operand,
            patch=patch, entry=entry, metadata=metadata, origin=origin, goal=goal, phase=phase,
        ))
        if group == 8:
            cache_pc = patch - 4 * cut
            visits[-1].update(
                cache_pc=cache_pc, store_pc=cache_pc - 4 * (gap + 1),
                history=("dependent" if metadata & 32 else "independent" if metadata & 16 else "nop"),
                bank_rising=bool(bank_word & 0x10000),
                open_age=[(stamp[0] - bank_hi) & MASK, (stamp[0] - bank_lo) & MASK],
            )
    return dict(profile=profile, count=count, errors=errors, elapsed=elapsed, ri_before=ri_before,
                ri_after=ri_after, code=code, wrapper=wrapper, h_sync=h_sync, leap=leap, visits=visits)


def pair_openings_match(a, b):
    return (a["phase"] is not None and a["phase"] == b["phase"]
            and a["bank_rising"] and b["bank_rising"]
            and max(a["open_age"][0], b["open_age"][0]) <= min(a["open_age"][1], b["open_age"][1]))


def paired_cycles(visits):
    series = defaultdict(dict)
    for v in visits:
        if (v["group"] != "JR" and v["stage"] and v["phase"] is not None
                and v.get("history", "nop") == "nop"):
            series[v["group"], v["mode"], v["cut"], v["setup"], v["phase"]][v["gap"], v["store"]] = v
    result = []
    for (group, mode, cut, setup, phase), samples in series.items():
        for (gap, store), active in samples.items():
            if store != "patch" or (gap, "sham") not in samples:
                continue
            control = samples[gap, "sham"]
            if group == "pair" and not pair_openings_match(active, control):
                continue
            patch, sham = active["clocks"], control["clocks"]
            pair = dict(group=group, mode=mode, cut=cut, gap=gap, setup=setup,
                        phase=phase, patch=patch, sham=sham, excess=patch - sham)
            if (0, "no-store") in samples:
                baseline = samples[0, "no-store"]["clocks"]
                pair.update(no_store=baseline, patch_minus_no_store=patch - baseline,
                            sham_minus_no_store=sham - baseline)
            result.append(pair)
    return result


def summarize(packet):
    print(f"{packet['count']} visits, guest mask {packet['errors']:#x}, {packet['elapsed']} Count")
    visits = packet["visits"]
    print("Row errors", dict(Counter(f"{v['errors']:#x}" for v in visits if v["errors"])))
    phase_counts = Counter((v["goal"], v["phase"] if v["phase"] is not None else -1) for v in visits)
    print("Requested and observed phase (-1 means invalid)", sorted(phase_counts.items()))
    print("CACHE fixture    layout gap cut mode         store    executed  CPU clocks")
    index = defaultdict(list)
    branch = defaultdict(list)
    for v in visits:
        if v["group"] != "JR":
            if not v["sham"]:
                index[v["group"], v["setup"], v["gap"], v["cut"], v["mode"],
                      v["store"], v.get("history", "")].append(v)
        else:
            branch[v["setup"], v["mode"], v["cut"]].append(v)
    for key, group in index.items():
        fixture, layout, gap, cut, mode, store, history = key
        executed = tuple(sorted({v["executed"] for v in group}))
        elapsed = [v["clocks"] for v in group]
        print(f"{fixture:16} {layout:6} {gap:3} {cut:3} {mode:<12} {store:<8} "
              f"{str(executed):<9} {min(elapsed)}…{max(elapsed)} {history}".rstrip())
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
