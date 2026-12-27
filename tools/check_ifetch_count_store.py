#!/usr/bin/env python3
"""Decode #1457 CSS1 and compare the fixed-phase store and ALU visits."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s13I")
ROW = Struct(">30I")
PROFILES = (0x34, 0x38)
PCS = (0xA4000800, 0xA4001800)
GAPS = ("first-to-count", "count-to-use", "use-to-return")
POSITIONS = ((0, 0), *product(range(len(GAPS)), range(1, 4)))
SENTINEL = 0xBE5819F3
PRIMER = 0x9B6239D5
TIMING = ("opening_count", "positioned_consumer", "positioned_late", "adjusted_clocks")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "CSS1"):
            raise ValueError("Expected a #1457 CSS1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated CSS1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, ledger,
     origin, busy_before, busy_after, compare_before, compare_after) = HEADER.unpack_from(raw)
    schedule = list(product(PCS, range(6), POSITIONS, (0, 1), (0, 1)))
    if profile == PROFILES[1]:
        schedule.reverse()
    if (magic != b"CSS1" or version != 1 or profile not in PROFILES or stride != ROW.size or
            expected != len(schedule) or complete > expected or
            len(raw) != HEADER.size + complete * ROW.size or
            (runner, ledger) != (0x801EA000, 0xA4000C00) or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect CSS1 packet length or selection")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        pc, phase, pos, gap, first, final, bad, clocks = w[:8]
        if (pc, phase, (pos, gap), first, final) != schedule[index]:
            raise ValueError(f"Incorrect CSS1 schedule at row {index}")
        opening, closing = w[8:11], w[11:14]
        lo, hi, ri0, ri1, seed, prime, first_word, start, end, marker, vi, done = w[14:26]
        final_word, copy, sp0, sp1 = w[26:]
        # The Count instruction moves only in the first gap arm. The outer
        # bracket gains one 30-clock SP fetch slot per inserted instruction.
        count_position = 15 * gap if pos == 0 else 0
        consumer = final_word if final else copy
        rows.append(dict(pc=pc, phase=phase, position=GAPS[pos], gap=gap, first_store=bool(first),
                         final_store=bool(final), flags=bad, clocks=clocks, open=opening, close=closing,
                         edge=(lo, hi), ri=(ri0, ri1), seed=seed, prime=prime, first_word=first_word,
                         start=start, end=end, final_word=final_word, copy=copy, marker=marker, vi=vi,
                         done=done, sp=(sp0, sp1), opening_count=relative(start, opening[2]),
                         positioned_consumer=relative(consumer, start) - count_position,
                         positioned_late=relative(end, start) - count_position,
                         consumer_minus_late=relative(consumer, end), adjusted_clocks=clocks - 30 * gap))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                busy=(busy_before, busy_after), compare=(compare_before, compare_after),
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"]) or
            packet["compare"][0] != packet["compare"][1] or packet["result"] not in (None, [1, 0, 0, 0])):
        raise ValueError(f"CSS1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for r in packet["rows"]:
        lo, hi = r["edge"]
        ri0, ri1 = r["ri"]
        if (r["flags"] or r["done"] != 1 or r["seed"] or not r["clocks"] or
                r["clocks"] != cycles(r["open"] + r["close"]) or
                launch_phase(r["open"], packet["origin"]) != r["phase"] or r["vi"] or
                r["sp"][0] != r["sp"][1] or r["sp"][0] & 0xD != 1 or
                not 0 <= relative(hi, lo) <= 96 or relative(r["open"][2], hi) < 384 or
                relative(r["open"][2], lo) > 512 or ri0 != ri1 or ri0 & 0x30000 != 0x30000 or
                r["prime"] != PRIMER or r["marker"] != 0x54BC or
                r["first_word"] != (r["start"] if r["first_store"] else SENTINEL) or
                (r["final_word"] != SENTINEL) != r["final_store"] or
                (r["final_store"] and r["copy"] != r["start"])):
            raise ValueError(f"Invalid CSS1 measurement at {r['pc']:#x}, phase {r['phase']}, "
                             f"{r['position']}/{r['gap']}, {r['first_store']}/{r['final_store']}")


def timings(packet):
    return {(r["pc"], r["phase"], r["position"], r["gap"], r["first_store"], r["final_store"]):
            tuple(r[name] for name in TIMING) for r in packet["rows"]}


def contrasts(packet):
    points = timings(packet)
    for key, values in points.items():
        pc, phase, position, gap, first, final = key
        control = points.get((pc, phase, position, gap, False, final))
        if first and control is not None:
            yield dict(pc=pc, phase=phase, position=position, gap=gap, final_store=final,
                       first_store_minus_alu=dict(zip(TIMING, (a - b for a, b in zip(values, control, strict=True)))))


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
                raise ValueError("CSS1 reciprocal timing mismatch")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(dict(packet, contrasts=list(contrasts(packet))), indent=2))


if __name__ == "__main__":
    main()
