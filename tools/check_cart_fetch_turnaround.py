#!/usr/bin/env python3
"""Decode FST1 and pair each store width or position against its NOP sham."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">184I")
ROW = Struct(">46I")
WIDTHS = ("nop1", "sw1", "sd1", "nop8", "sw8", "sd8")
INGRESS = ("delay", "early2", "early4", "early8")
ARMS = WIDTHS + INGRESS + WIDTHS
METRICS = ("entry", "issue", "ordered", "internal", "caller", "return")
BODY_BYTES = 64
DMEM_CELLS = len(WIDTHS + INGRESS)
PHASES = 6
MARKER, HIGH, LOW = 0x7354, 0x71B29D46, 0x5A37C498
STATE = "mi mask cause sp dp start end current ai_len ai pi si".split()


def elapsed(close, opening):
    return (close - opening) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2511, 0, "FST1"):
            raise ValueError("Expected the #2511 FST1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated FST1 header")
    words = HEADER.unpack_from(raw)
    p = dict(zip(
        "magic version stride expected complete flags elapsed_count profile "
        "runner jump dmem ram rom_offset rom_stride body_bytes age".split(), words,
    ))
    if ((p["magic"], p["version"], p["stride"], p["body_bytes"]) != (0x46535431, 1, ROW.size, BODY_BYTES)
            or p["profile"] not in (0, 1) or (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("Unexpected FST1 layout")
    order = []
    for visit in range(2):
        reverse = bool(visit ^ p["profile"])
        order.extend((visit, cell, phase)
                     for cell in sorted(range(len(ARMS)), reverse=reverse)
                     for phase in sorted(range(PHASES), reverse=reverse))
    if p["expected"] != len(order) or p["complete"] > len(order) or len(raw) != HEADER.size + p["complete"] * ROW.size:
        raise ValueError("Invalid FST1 packet length")
    p.update(cart_identity=words[16:21], qualified=bool(words[21]), pi_timing=words[22:30], pi_after=words[30:38],
             before=dict(zip(STATE, words[38:50])), after=dict(zip(STATE, words[50:62])),
             video_saved=words[62:76], video_live=words[76:90], video_restored=words[90:104],
             data_saved=(words[104:124], words[124:144]), data_restored=(words[144:164], words[164:184]),
             mailbox=mailbox, rows=[])
    for i, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, cell, phase = order[i]
        name = ARMS[cell]
        dest = "ram" if cell >= DMEM_CELLS else "dmem"
        body = WIDTHS.index(name) if name in WIDTHS else 0
        entry = 0xB0000000 + p["rom_offset"] + body * p["rom_stride"]
        if r[:2] != (visit, cell) or r[7:10] != (p[dest], entry, phase):
            raise ValueError(f"Unexpected FST1 visit {i}")
        stamps, ri = r[16:24], r[10:14]
        c0, c1, opening, enter, issue, ordered, returned, exit_stamp = stamps
        age = (elapsed(opening, ri[1]), elapsed(opening, ri[0]))
        if not r[2]:
            width = 8 if name.startswith("sd") else 0 if name.startswith("nop") else 4
            slots = 8 if name in ("sw8", "sd8") else 1
            expected = [0xD04A1E83 ^ (0x231 * word) for word in range(20)]
            if width:
                for slot in range(8 - slots, 8):
                    expected[2 + 2 * slot] = HIGH if width == 8 else LOW
                    if dest == "ram" and width == 8:
                        expected[3 + 2 * slot] = LOW
            if ((r[24], r[25], r[26:]) != (expected[16], MARKER + body, tuple(expected))
                    or elapsed(c1, c0) not in (1, 2) or 2 * (opening % 3) + elapsed(c1, c0) - 1 != phase):
                raise ValueError(f"Inconsistent FST1 guest witnesses at row {i}")
        p["rows"].append(dict(visit=visit, cell=cell, phase=phase, arm=name, target=dest, pc=entry, flags=r[2],
                              mi_before=r[3], mi_after=r[4], pi_before=r[5], pi_after=r[6], ri=ri,
                              age=age, beam=r[14:16], count=stamps, loaded=r[24], marker=r[25], settled=r[26:],
                              entry=elapsed(enter, opening), issue=elapsed(issue, enter),
                              ordered=elapsed(ordered, issue), internal=elapsed(ordered, enter),
                              caller=elapsed(returned, opening), **{"return": elapsed(returned, exit_stamp)}))
    return p


def contrasts(packet):
    cohorts = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"]:
            cohorts[row["target"], row["visit"], row["phase"]][row["arm"]] = row
    result = []
    for (target, visit, phase), arms in cohorts.items():
        for name, row in arms.items():
            bases = {
                "sw1": ("nop1",), "sd1": ("nop1", "sw1"),
                "sw8": ("nop8",), "sd8": ("nop8", "sw8"),
                "delay": ("nop1",), "early2": ("nop1",), "early4": ("nop1",), "early8": ("nop1",),
            }.get(name, ())
            for base in bases:
                if base not in arms:
                    continue
                other = arms[base]
                matched = (row["ri"][2] == other["ri"][2] and
                           max(row["age"][0], other["age"][0]) <= min(row["age"][1], other["age"][1]))
                result.append(dict(target=target, visit=visit, phase=phase, arm=name, base=base, matched=matched,
                                   **{metric: row[metric] - other[metric] for metric in METRICS}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.packets:
        packet = decode(path.read_bytes())
        pairs = contrasts(packet)
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs)))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}, "
              f"{sum(r['matched'] for r in pairs)}/{len(pairs)} RI-matched contrasts")
        groups = defaultdict(list)
        for row in pairs:
            groups[row["target"], row["arm"], row["base"]].append(row)
        for key, arms in groups.items():
            spans = {m: (min(r[m] for r in arms), max(r[m] for r in arms)) for m in METRICS}
            print(f"  {' '.join(key)} {spans}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
