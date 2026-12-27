"""Decode #1457 CBI1 SP Count, branch and store scopes."""

import argparse
from collections import Counter
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s14I")
ROW = Struct(">29I")
PROFILES = (0x2C, 0x30)
PLACEMENTS = (0xA4000800, 0xA4000810, 0xA4001800, 0xA4001810)
DELAYS = (0, 1, 30, 31, 32, 89, 90, 91, 92, 149, 150, 151, 152,
          869, 870, 871, 872, 899, 900, 901, 929, 930, 931, 932, 989, 990, 991, 992)
CASES = ((1, 0), (1, 1)) + tuple((0, delay) for delay in DELAYS)
CONSUMERS = ("dependent-sw", "independent-sw", "alu")
PRIMER = 0x9B6239D5
SENTINEL = 0xBE5819F3
TIMING = ("opening_count", "last_count", "store_interval", "gpr_interval", "clocks")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "CBI1"):
            raise ValueError("Expected a #1457 CBI1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CBI1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, ledger,
     origin, offset, busy_before, busy_after, compare_before, compare_after) = HEADER.unpack_from(data)
    schedule = list(product(PLACEMENTS, range(6), CASES, range(len(CONSUMERS))))
    if profile == PROFILES[1]:
        schedule.reverse()
    if (magic != b"CBI1" or version != 1 or stride != ROW.size or profile not in PROFILES or
            expected != len(schedule) or complete > expected or
            len(data) != HEADER.size + complete * ROW.size or
            (runner, ledger, offset) != (0x801EA000, 0xA4000C00, 0x14) or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect CBI1 packet layout or selection")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        pc, phase, delay, equal, consumer, bad, row_origin = w[:7]
        if (pc, phase, (equal, delay), consumer) != schedule[index] or row_origin != origin:
            raise ValueError(f"Unexpected CBI1 row {index}")
        opening, closing = w[7:10], w[10:13]
        lo, hi, ri_before, ri_after, seed, prime, first, start, end, marker, vi, done = w[13:25]
        last, final, sp_before, sp_after = w[25:]
        if seed != delay and done:
            raise ValueError(f"Incorrect CBI1 seed at row {index}")
        rows.append(dict(pc=pc, sequence=pc + offset, phase=phase, delay=delay, equal=bool(equal),
                         consumer=CONSUMERS[consumer], flags=bad, open=opening, close=closing,
                         edge=(lo, hi), ri=(ri_before, ri_after), prime=prime, first_word=first,
                         start=start, end=end, marker=marker, vi=vi, done=done, last_spin=last,
                         final_word=final, sp=(sp_before, sp_after),
                         opening_count=relative(start, opening[2]) if done else None,
                         last_count=relative(last, start) if done and not equal and delay else None,
                         store_interval=relative(final, start) if done else None,
                         gpr_interval=relative(end, start) if done else None,
                         clocks=cycles(opening + closing) if done else None))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                busy=(busy_before, busy_after), compare=(compare_before, compare_after),
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"]) or
            packet["compare"][0] != packet["compare"][1] or packet["result"] not in (None, [1, 0, 0, 0])):
        raise ValueError(f"CBI1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for row in packet["rows"]:
        start = row["start"]
        lo, hi = row["edge"]
        opening = row["open"]
        ri_before, ri_after = row["ri"]
        first_word = (start, PRIMER, SENTINEL)[CONSUMERS.index(row["consumer"])]
        if (row["flags"] or row["done"] != 1 or row["clocks"] is None or
                launch_phase(opening, packet["origin"]) != row["phase"] or
                any(status & 0xD != 1 for status in row["sp"]) or row["vi"] or
                row["prime"] != PRIMER or row["marker"] != 0x54BC or
                ri_before != ri_after or ri_before & 0x30000 != 0x30000 or
                not 0 <= relative(hi, lo) <= 96 or relative(opening[2], hi) < 384 or
                relative(opening[2], lo) > 512 or
                row["first_word"] != first_word or
                (row["last_count"] is None and relative(row["last_spin"], start) != row["delay"]) or
                not timing_valid(row)):
            raise ValueError(f"Invalid CBI1 measurement at {row['sequence']:#x}, phase {row['phase']}, "
                             f"delay {row['delay']}, {row['consumer']}")


def timing_valid(row):
    phase = row["phase"]
    first = 31 if phase in (0, 4, 5) else 30
    last = row["last_count"]
    slots = 0
    if last is not None:
        trips, remainder = divmod(last - first, 60)
        if trips < 0 or remainder or last < row["delay"] or (trips and last - 60 >= row["delay"]):
            return False
        slots = 4 * (1 + trips)
    elif row["equal"]:
        slots = 4 + (row["delay"] == 0)
    alu = row["consumer"] == "alu"
    return (row["opening_count"] == (119, 121, 120, 120, 120, 120)[phase] and
            row["store_interval"] == first + 15 + 15 * slots and
            row["gpr_interval"] == 62 + 15 * slots - 2 * alu and
            row["clocks"] == (429, 431, 430)[phase % 3] + 30 * slots - 3 * alu)


def timings(packet):
    return {(row["pc"], row["phase"], row["equal"], row["delay"], row["consumer"]):
            tuple(row[name] for name in TIMING) for row in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.check or args.reciprocal:
            check(packet)
        if args.reciprocal:
            other = decode(args.reciprocal.read_bytes())
            check(other)
            if packet["profile"] == other["profile"] or timings(packet) != timings(other):
                raise ValueError("CBI1 reciprocal timing mismatch")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    if args.json:
        print(json.dumps(packet, indent=2))
        return
    print(f"CBI1 {packet['profile']:#x}, {packet['complete']}/{packet['expected']} rows, "
          f"ROM flags {packet['flags']:#x}")
    counts = Counter(row["flags"] for row in packet["rows"])
    print("Row flags:", ", ".join(f"{flag:#x} × {count}" for flag, count in sorted(counts.items())))
    for placement in PLACEMENTS:
        for name in CONSUMERS:
            rows = [row for row in packet["rows"] if row["pc"] == placement and row["consumer"] == name
                    and not row["equal"] and row["done"]]
            immediate = sorted({(row["store_interval"], row["gpr_interval"])
                                for row in rows if row["delay"] == 0})
            boundary = sorted({(row["store_interval"], row["gpr_interval"])
                               for row in rows if row["delay"] == 900})
            print(f"{placement:#010x} {name:15} immediate {immediate}, +900 {boundary} "
                  "(store, late GPR) Count")
    if args.reciprocal:
        print("Reciprocal normalized timings agree for every row")


if __name__ == "__main__":
    main()
