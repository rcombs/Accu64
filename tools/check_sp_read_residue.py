"""Decode the #1492 SPR2 load-use and pair timing scopes."""

import argparse
from collections import Counter
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s42I")
ROW = Struct(">20I")
TARGETS = ("DMEM", "IMEM", "STATUS", "DMA_BUSY", "DMA_FULL")
ADDRESSES = (0xA4000100, 0xA4001100, 0xA4040010, 0xA4040018, 0xA4040014)
SHAPES = ("immediate", "delayed", "independent", "chained-pair", "independent-pair")
GUARD = 0x4AE671CB
XOR = 0x52D3


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1492, 0, "SPR2"):
            raise ValueError("Expected a #1492 SPR2 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SPR2 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, complete, flags, origin, prime_end, entry, lw, close = h[:11]
    before, after = h[11:27], h[27:43]
    cells = tuple(product(range(6), range(len(TARGETS)), range(len(SHAPES)), range(2)))
    if (magic != b"SPR2" or version != 1 or profile not in (3, 4) or expected != 2 * len(cells) or
            complete > expected or len(data) != HEADER.size + complete * ROW.size or
            not entry <= lw < close < entry + 0x400 or close - lw != 28 or
            (mailbox is not None and mailbox["parameter"] != profile)):
        raise ValueError("Invalid SPR2 layout or selection")
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, phase, target, shape, sham, bad = raw[:6]
        stamp, edge, ri = raw[6:12], raw[12:14], raw[14:16]
        first, second, used, done = raw[16:]
        ordinal, cell = divmod(index, len(cells))
        if bool(ordinal) != (profile == 4):
            cell = len(cells) - 1 - cell
        if visit != ordinal or (phase, target, shape, sham) != cells[cell]:
            raise ValueError(f"Unexpected SPR2 row {index}")
        rows.append(dict(visit=visit, phase=phase, target=TARGETS[target], address=ADDRESSES[target],
                         shape=SHAPES[shape], sham=bool(sham), flags=bad, stamp=stamp, edge=edge,
                         ri=ri, first=first, second=second, used=used, done=done,
                         clocks=cycles(stamp) if done else None))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                prime_end=prime_end, entry=entry, lw=lw, close=close, before=before, after=after,
                result=mailbox["result"] if mailbox else None, rows=rows)


def measurements(packet):
    return {(r["visit"], r["phase"], r["target"], r["shape"], r["sham"]): r["clocks"]
            for r in packet["rows"]}


def check(packet):
    if (packet["flags"] or packet["expected"] != packet["complete"] or
            packet["result"] not in (None, [1, 0, 0, 0])):
        raise ValueError(f"SPR2 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for row in packet["rows"]:
        pair = row["shape"].endswith("pair")
        memory = row["target"] in TARGETS[:2]
        first = 4 if memory else packet["before"][0] if row["target"] == "STATUS" else 0
        second = (GUARD if memory else first) if pair else 0
        lo, hi = row["edge"]
        ri_before, ri_after = row["ri"]
        stamp = row["stamp"]
        extra = 0
        if not row["sham"]:
            if pair:
                extra = (54 if memory else 42) + (row["phase"] % 3 in (1, 2))
            else:
                extra = ((27 if memory else 21) + (row["phase"] % 3 == 2) +
                         (row["shape"] == "immediate"))
        if (row["flags"] or row["done"] != 1 or row["clocks"] is None or
                launch_phase(stamp[:3], packet["origin"]) != row["phase"] or
                not 0 <= relative(hi, lo) <= 96 or relative(stamp[2], hi) < 96 or
                relative(stamp[2], lo) > 224 or ri_before != ri_after or ri_before & 0x30000 != 0x30000 or
                row["clocks"] != 9 + extra or
                (row["first"], row["second"], row["used"]) != (first, second, (second if pair else first) ^ XOR)):
            raise ValueError(f"Invalid SPR2 measurement for {row['target']} {row['shape']}, phase {row['phase']}")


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
            if packet["profile"] == other["profile"] or measurements(packet) != measurements(other):
                raise ValueError("SPR2 reciprocal timing mismatch")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    if args.json:
        print(json.dumps(packet, indent=2))
        return
    print(f"SPR2 {packet['profile']:#x}, {packet['complete']}/{packet['expected']} rows, "
          f"ROM flags {packet['flags']:#x}")
    print("Row flags:", dict(Counter(r["flags"] for r in packet["rows"])))
    samples = measurements(packet)
    for target, shape in product(TARGETS, SHAPES):
        phases = [sorted({samples[(v, p, target, shape, False)] - samples[(v, p, target, shape, True)]
                          for v in (0, 1) if all(samples.get((v, p, target, shape, sham)) is not None
                                                for sham in (False, True))}) for p in range(6)]
        print(f"{target:8} {shape:16} CPU clocks above matched sham {phases}")
    if args.reciprocal:
        print("All reciprocal timing values agree")


if __name__ == "__main__":
    main()
