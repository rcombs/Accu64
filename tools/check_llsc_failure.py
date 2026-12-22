#!/usr/bin/env python3
"""Decode SCF1 failed-SC timing and D-cache allocation visits."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID = 1643
HEADER = Struct(">24I")
ROW = Struct(">35I")
MODES = ("sham", "sc", "sham-lw", "sc-lw", "sw-lw")
MASK = 0xFFFFFFFF


def delta(a, b):
    return (a - b) & MASK


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    else:
        mailbox = None
    if len(raw) < HEADER.size:
        raise ValueError("short SCF1 header")
    (magic, version, argument, stride, complete, expected, flags, elapsed, code, op, load,
     target, primer, value, written, ri0, ri1, *setup) = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (0x53434631, 1, ROW.size) or argument not in (0, 1, 2)
            or expected != (120 if argument else 40) or complete > expected
            or len(raw) != HEADER.size + complete * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, argument))):
        raise ValueError("invalid SCF1 packet")
    rows = []
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        visit, phase, mode, hot, problems, cycles, follow, ri_before, origin, *sample = row
        if visit > 1 or phase > 5 or mode >= len(MODES) or hot > 1:
            raise ValueError("invalid SCF1 visit")
        counts = sample[:9]
        (stamp, result, address, word, linked, ll0, ll1, tag0, tag1,
         edge0, edge1, gate, ri_close, prime, backing, done) = sample[10:]
        rows.append(dict(
            visit=visit, phase=phase, mode=MODES[mode], hot=bool(hot), flags=problems,
            consume_cycles=cycles, follow_cycles=follow, origin=origin, counts=counts,
            after_op=stamp, result=result, address=address, word=word, linked=linked,
            lladdr=[ll0, ll1], tags=[tag0, tag1], ri=[ri_before, ri_close],
            edge=[edge0, edge1], gate=gate, prime=prime, backing=backing, done=bool(done),
            op_count=delta(stamp, counts[2]), opening=[delta(counts[2], edge1), delta(counts[2], edge0)],
        ))
    return dict(version=version, argument=argument, complete=complete, expected=expected, flags=flags,
                elapsed=elapsed, pcs=dict(code=code, op=op, load=load), target=target, primer=primer,
                value=value, written=written, ri=[ri0, ri1], vi=setup[:6], origin=setup[6], rows=rows)


def check(packet, allow_flags=0):
    if packet["flags"] & ~allow_flags or packet["complete"] != packet["expected"]:
        raise ValueError(f"SCF1 flags {packet['flags']:#x}, "
                         f"{packet['complete']}/{packet['expected']} visits")
    phases = range(6) if packet["argument"] else (0, 3)
    cells = [(phase, mode, hot) for phase in phases for mode in MODES for hot in (False, True)]
    visits = (1, 0) if packet["argument"] == 2 else (0, 1)
    sequence = [(visit, *cell) for visit in visits for cell in (reversed(cells) if visit else cells)]
    for row, identity in zip(packet["rows"], sequence, strict=True):
        if ((row["visit"], row["phase"], row["mode"], row["hot"]) != identity
                or not row["done"] or row["flags"] & ~allow_flags):
            raise ValueError(f"bad SCF1 visit {identity}")


def contrasts(packet):
    groups = {}
    for row in packet["rows"]:
        if row["done"] and not row["flags"] & 4:
            groups.setdefault((row["visit"], row["phase"]), {})[row["mode"], row["hot"]] = row
    for (visit, phase), group in groups.items():
        if len(group) != 2 * len(MODES):
            continue
        lo = max(row["opening"][0] for row in group.values())
        hi = min(row["opening"][1] for row in group.values())
        hot_minus_cold = {mode: group[mode, True]["consume_cycles"] - group[mode, False]["consume_cycles"]
                          for mode in MODES}
        load_effect = {str(hot).lower(): group["sc-lw", hot]["follow_cycles"]
                       - group["sham-lw", hot]["follow_cycles"] for hot in (False, True)}
        yield dict(visit=visit, phase=phase, opening_intersection=[lo, hi] if lo <= hi else None,
                   consume_hot_minus_cold=hot_minus_cold, lw_after_sc_minus_sham=load_effect,
                   sc_cache_interaction=hot_minus_cold["sc"] - hot_minus_cold["sham"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(contrasts(packet))
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
