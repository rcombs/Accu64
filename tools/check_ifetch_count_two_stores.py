#!/usr/bin/env python3
"""Decode #1457 C2S1 and compute the two-store interaction at each edge."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s13I")
ROW = Struct(">29I")
PROFILES = (0x3C, 0x40)
PCS = (0xA4000800, 0xA4001800)
GROUPS = tuple(product(PCS, range(6), range(3), (0, 2)))
EDGES = ("opening_count", "immediate_count", "late_count", "outer_clocks")
PRIMER, TAG, UNTOUCHED = 0x9B6239D5, 0x54BC, 0xBE5819F3


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "C2S1"):
            raise ValueError("Expected the #1457 C2S1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated C2S1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, ledger,
     origin, busy0, busy1, compare0, compare1) = HEADER.unpack_from(raw)
    schedule = [(*group, stores) for group in GROUPS for stores in range(4)]
    if profile == PROFILES[1]:
        schedule.reverse()
    if (magic != b"C2S1" or version != 1 or profile not in PROFILES or stride != ROW.size or
            expected != len(schedule) or complete > expected or
            len(raw) != HEADER.size + complete * ROW.size or
            (runner, ledger) != (0x801EA000, 0xA4000C00) or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect C2S1 packet length or selection")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        pc, phase, spacing, count_gap, stores, bad, clocks = words[:7]
        if (pc, phase, spacing, count_gap, stores) != schedule[i]:
            raise ValueError(f"Incorrect C2S1 schedule at row {i}")
        opening, closing = words[7:10], words[10:13]
        lo, hi, ri0, ri1, seed, prime, word1, start, late, tag, vi, done = words[13:25]
        word2, early, sp0, sp1 = words[25:]
        rows.append(dict(pc=pc, phase=phase, spacing=spacing, count_gap=count_gap, stores=stores,
                         flags=bad, open=opening, close=closing, edge=(lo, hi), ri=(ri0, ri1),
                         seed=seed, prime=prime, words=(word1, word2), start=start, early=early,
                         late=late, tag=tag, vi=vi, done=done, sp=(sp0, sp1),
                         opening_count=relative(start, opening[2]), immediate_count=relative(early, start),
                         late_count=relative(late, start), outer_clocks=clocks))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                busy=(busy0, busy1), compare=(compare0, compare1), rows=rows,
                result=mailbox["result"] if mailbox else None)


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"]) or
            packet["compare"][0] != packet["compare"][1] or packet["result"] not in (None, [1, 0, 0, 0])):
        raise ValueError(f"C2S1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for r in packet["rows"]:
        lo, hi = r["edge"]
        ri0, ri1 = r["ri"]
        words = tuple(value if r["stores"] & bit else UNTOUCHED
                      for bit, value in ((1, PRIMER), (2, TAG)))
        if (r["flags"] or r["done"] != 1 or r["seed"] or r["prime"] != PRIMER or
                r["tag"] != TAG or r["words"] != words or r["vi"] or
                r["sp"][0] != r["sp"][1] or r["sp"][0] & 0xD != 1 or
                r["outer_clocks"] != cycles(r["open"] + r["close"]) or
                launch_phase(r["open"], packet["origin"]) != r["phase"] or
                not 0 <= relative(hi, lo) <= 96 or relative(r["open"][2], hi) < 384 or
                relative(r["open"][2], lo) > 512 or ri0 != ri1 or ri0 & 0x30000 != 0x30000):
            raise ValueError(f"Invalid C2S1 row for PC {r['pc']:#x}, phase {r['phase']}")
    for i in range(0, packet["complete"], 4):
        group = packet["rows"][i:i + 4]
        lower = max(relative(r["open"][2], r["edge"][1]) for r in group)
        upper = min(relative(r["open"][2], r["edge"][0]) for r in group)
        if lower > upper or len({r["ri"][0] for r in group}) != 1:
            raise ValueError(f"C2S1 RI phase mismatch in group starting at row {i}")


def timings(packet):
    return {(r["pc"], r["phase"], r["spacing"], r["count_gap"], r["stores"]):
            tuple(r[edge] for edge in EDGES) for r in packet["rows"]}


def interactions(packet):
    points = timings(packet)
    for group in GROUPS:
        if all((*group, mask) in points for mask in range(4)):
            neither, first, second, both = (points[(*group, mask)] for mask in range(4))
            effect = [d - b - c + a for a, b, c, d in zip(neither, first, second, both, strict=True)]
            yield dict(zip(("pc", "phase", "spacing", "count_gap"), group),
                       interaction=dict(zip(EDGES, effect)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.check or args.reciprocal:
            check(packet)
        if args.reciprocal:
            other = decode(args.reciprocal.read_bytes())
            check(other)
            if packet["profile"] == other["profile"] or timings(packet) != timings(other):
                raise ValueError("C2S1 reciprocal timing mismatch")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(dict(packet, interactions=list(interactions(packet))), indent=2))


if __name__ == "__main__":
    main()
