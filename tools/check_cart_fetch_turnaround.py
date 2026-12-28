#!/usr/bin/env python3
"""Decode FST1 and FSP1, and pair cartridge store widths and positions."""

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
PRIME = Struct(">7I")
WIDTHS = ("nop1", "sw1", "sd1", "nop8", "sw8", "sd8")
INGRESS = ("delay", "early2", "early4", "early8")
ARMS = WIDTHS + INGRESS + WIDTHS
POSITION = ("nop8", "sw8", "sd8", "sw-first", "sw-last", "sw-ends", "sw-last2",
            "sd-first", "sd-last", "sd-ends", "sd-last2", "nop8-late")
POSITION_BODY = (3, 4, 5, *range(6, 15))
POSITION_MASK = (0, 0xFF, 0xFF, 1, 0x80, 0x81, 0xC0, 1, 0x80, 0x81, 0xC0, 0)
POSITION_DEST = (0, 0xFF, 0xFF, 0x80, 0x80, 0xC0, 0xC0, 0x80, 0x80, 0xC0, 0xC0, 0)
SCOPES = {0x46535431: (2511, "FST1"), 0x46535031: (2514, "FSP1"), 0x46505231: (2514, "FPR1")}
PRIME_PLACEMENTS = ("none", "sink-row", "other-row", "other-bank")
PRIME_ADDRESSES = (0, 0xA01B0A80, 0xA01B1280, 0xA0221280)
PRIME_BODIES = (0, 3, 7)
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
    if len(raw) < HEADER.size:
        raise ValueError("Truncated FST1 header")
    words = HEADER.unpack_from(raw)
    p = dict(zip(
        "magic version stride expected complete flags elapsed_count profile "
        "runner jump dmem ram rom_offset rom_stride body_bytes age".split(), words,
    ))
    scope = SCOPES.get(p["magic"])
    referenced = p["version"] == 2
    if (scope is None or p["version"] not in (1, 2) or (p["stride"], p["body_bytes"]) != (ROW.size, BODY_BYTES)
            or (referenced and scope[1] == "FPR1")
            or p["profile"] not in ((2, 3) if scope[1] == "FPR1" or referenced and scope[1] == "FST1"
                                    else (4, 5) if referenced else (0, 1))
            or (mailbox and
                (mailbox["id"], mailbox["raw_magic"], mailbox["status"], mailbox["parameter"]) !=
                (*scope, 0, p["profile"]))):
        raise ValueError("Unexpected cartridge store scope layout")
    primed = scope[1] == "FPR1"
    positional = scope[1] != "FST1"
    names = ("nop8", "sw-first", "sd-first") * len(PRIME_PLACEMENTS) if primed else POSITION if positional else ARMS
    order = []
    for visit in range(2):
        reverse = bool(visit ^ (p["profile"] & 1))
        order.extend((visit, cell, phase)
                     for cell in sorted(range(len(names)), reverse=reverse)
                     for phase in sorted(range(PHASES), reverse=reverse))
    row_end = HEADER.size + p["complete"] * ROW.size
    size = row_end + (PRIME.size * p["complete"] if primed else 4 if referenced else 0)
    if p["expected"] != len(order) or p["complete"] > len(order) or len(raw) != size:
        raise ValueError("Invalid FST1 packet length")
    p.update(cart_identity=words[16:21], qualified=bool(words[21]), pi_timing=words[22:30], pi_after=words[30:38],
             before=dict(zip(STATE, words[38:50])), after=dict(zip(STATE, words[50:62])),
             video_saved=words[62:76], video_live=words[76:90], video_restored=words[90:104],
             data_saved=(words[104:124], words[124:144]), data_restored=(words[144:164], words[164:184]),
             mailbox=mailbox, rows=[])
    origin = int.from_bytes(raw[row_end:row_end + 4], "big") if referenced else 0
    if referenced:
        p["phase_origin"] = origin
        if not p["flags"] and not origin:
            raise ValueError("Missing cartridge store DPC phase origin")
    for i, r in enumerate(ROW.iter_unpack(raw[HEADER.size:row_end])):
        visit, cell, phase = order[i]
        name = names[cell]
        dest = "ram" if positional or cell >= DMEM_CELLS else "dmem"
        position = PRIME_BODIES[cell % len(PRIME_BODIES)] if primed else cell
        body = POSITION_BODY[position] if positional else WIDTHS.index(name) if name in WIDTHS else 0
        cookie = body if body < len(WIDTHS) else 3
        entry = 0xB0000000 + p["rom_offset"] + body * p["rom_stride"]
        if r[:2] != (visit, cell) or r[7:10] != (p[dest], entry, phase):
            raise ValueError(f"Unexpected FST1 visit {i}")
        stamps, ri = r[16:24], r[10:14]
        c0, c1, opening, enter, issue, ordered, returned, exit_stamp = stamps
        count_half = elapsed(c1, c0) - 1
        sampled_phase = 2 * (elapsed(opening, origin) % 3) + count_half
        age = (elapsed(opening, ri[1]), elapsed(opening, ri[0]))
        width = 8 if name.startswith("sd") else 0 if name.startswith("nop") else 4
        destinations = POSITION_DEST[position] if positional else (0xFF if name in ("sw8", "sd8") else 0x80) if width else 0
        if not r[2]:
            expected = [0xD04A1E83 ^ (0x231 * word) for word in range(20)]
            for slot in range(8):
                if destinations & (1 << slot):
                    expected[2 + 2 * slot] = HIGH if width == 8 else LOW
                    if dest == "ram" and width == 8:
                        expected[3 + 2 * slot] = LOW
            if ((r[24], r[25], r[26:]) != (expected[16], MARKER + cookie, tuple(expected))
                    or count_half not in (0, 1) or elapsed(opening, c0) != 4 or sampled_phase != phase
                    or referenced and (ri[2] & 0x30000 != 0x30000 or not 0 <= age[1] - age[0] <= 128
                                       or not p["age"] <= age[0] <= p["age"] + 96)):
                raise ValueError(f"Inconsistent FST1 guest witnesses at row {i}")
        row = dict(visit=visit, cell=cell, phase=phase, arm=name, target=dest, pc=entry, flags=r[2],
                              width=width, store_addresses_mask=destinations,
                              store_slots_mask=POSITION_MASK[position] if positional else destinations,
                              mi_before=r[3], mi_after=r[4], pi_before=r[5], pi_after=r[6], ri=ri,
                              age=age, beam=r[14:16], count=stamps, loaded=r[24], marker=r[25], settled=r[26:],
                              entry=elapsed(enter, opening), issue=elapsed(issue, enter),
                              ordered=elapsed(ordered, issue), internal=elapsed(ordered, enter),
                              caller=elapsed(returned, opening), **{"return": elapsed(returned, exit_stamp)})
        if referenced:
            row.update(rcp_phase=sampled_phase, count_half=count_half)
        if primed:
            placement = cell // len(PRIME_BODIES)
            address, lo, hi, word, reset, remote, finish = PRIME.unpack_from(raw, row_end + i * PRIME.size)
            if not r[2] and (address != PRIME_ADDRESSES[placement] or ri[2] != ri[3]):
                raise ValueError(f"Inconsistent FPR1 prime address or refresh at row {i}")
            row["placement"] = PRIME_PLACEMENTS[placement]
            row["prime"] = dict(address=address, stamps=[lo, hi], word=word, reset_words=[reset, remote], finish=finish,
                                duration=elapsed(hi, lo), age=[elapsed(lo, ri[1]), elapsed(lo, ri[0])],
                                opening_after=elapsed(opening, hi), opening_from_start=elapsed(opening, lo))
        p["rows"].append(row)
    return p


def contrasts(packet):
    if packet["magic"] == 0x46505231:
        return prime_contrasts(packet)
    cohorts = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"]:
            cohorts[row["target"], row["visit"], row["phase"]][row["arm"]] = row
    bases_by_arm = {
        "sw1": ("nop1",), "sd1": ("nop1", "sw1"), "sw8": ("nop8",), "sd8": ("nop8", "sw8"),
        "delay": ("nop1",), "early2": ("nop1",), "early4": ("nop1",), "early8": ("nop1",),
        "nop8-late": ("nop8",),
    }
    for width in ("sw", "sd"):
        for positions in ("first", "last", "ends", "last2"):
            bases = ["nop8"]
            if positions == "last":
                bases.append(f"{width}-first")
            if positions in ("ends", "last2"):
                bases.append(f"{width}-last")
            if positions == "last2":
                bases.append(f"{width}-ends")
            if width == "sd":
                bases.append(f"sw-{positions}")
            bases_by_arm[f"{width}-{positions}"] = bases
    result = []
    for (target, visit, phase), arms in cohorts.items():
        for name, row in arms.items():
            for base in bases_by_arm.get(name, ()):
                if base not in arms:
                    continue
                other = arms[base]
                matched = (row["ri"][2] == other["ri"][2] and
                           max(row["age"][0], other["age"][0]) <= min(row["age"][1], other["age"][1]))
                result.append(dict(target=target, visit=visit, phase=phase, arm=name, base=base, matched=matched,
                                   **{metric: row[metric] - other[metric] for metric in METRICS}))
    return result


def prime_contrasts(packet):
    cohorts = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"]:
            cohorts[row["visit"], row["phase"]][row["placement"], row["arm"]] = row
    pairs = []
    for (visit, phase), rows in cohorts.items():
        for (placement, arm), row in rows.items():
            controls = []
            if arm != "nop8":
                controls.append((placement, "nop8"))
            if placement != "none":
                controls.append(("none", arm))
            for base in controls:
                other = rows.get(base)
                if other is None:
                    continue
                matched = (row["ri"][2] == other["ri"][2] and
                           max(row["age"][0], other["age"][0]) <= min(row["age"][1], other["age"][1]))
                pairs.append(dict(target=placement, visit=visit, phase=phase, arm=arm, base="/".join(base),
                                  matched=matched, **{metric: row[metric] - other[metric] for metric in METRICS}))
    return pairs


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
        if "phase_origin" in packet:
            failed |= any(not pair["matched"] for pair in pairs)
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
