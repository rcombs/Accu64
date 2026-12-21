#!/usr/bin/env python3
"""Decode SAL1 and retain signed slot costs for each instruction issuer."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">25I")
ROW = Struct(">30I")
ISSUERS = ("cached", "dmem", "imem")
MODES = ("single", "straight", "bne", "bnel-annul", "bnel-taken", "beql-far", "bnel-back")
ANNULLED = ("bnel-annul", "beql-far", "bnel-back")
PAIRS = (1, 32, 64)
MASK = (1 << 32) - 1


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2500, 0, "SAL1"):
            raise ValueError("Expected the #2500 SAL1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SAL1 header")
    h = HEADER.unpack_from(raw)
    magic, version, profile, expected, count, flags, elapsed = h[:7]
    if (magic, version) != (0x53414c31, 1) or profile not in (0, 1, 2):
        raise ValueError("Unknown SAL1 packet layout")
    if mailbox is not None and mailbox["parameter"] != profile:
        raise ValueError("SAL1 mailbox profile mismatch")
    cells = list(product(MODES, PAIRS, ISSUERS))
    order = [(v, *c) for v in range(2 if profile else 1)
             for c in (reversed(cells) if bool(v) ^ (profile == 2) else cells)]
    if expected != len(order) or count > expected or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Invalid SAL1 packet length")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, issuer, mode, pairs, words, faults = w[:6]
        if (issuer >= len(ISSUERS) or mode >= len(MODES) or
                (visit, MODES[mode], pairs, ISSUERS[issuer]) != order[index]):
            raise ValueError(f"Unexpected SAL1 visit at row {index}")
        start, returned, synced, witness = w[6:10]
        if not faults and (words != 8 + pairs * (1 if mode == 0 else 2) or
                           witness != (0 if MODES[mode] in ANNULLED else pairs)):
            raise ValueError(f"Invalid SAL1 body or witness at row {index}")
        rows.append(dict(visit=visit, issuer=ISSUERS[issuer], mode=MODES[mode], pairs=pairs,
                         words=words, faults=faults, start=start, returned=returned, synced=synced, witness=witness,
                         count=(returned - start) & MASK, sync_tail=(synced - returned) & MASK,
                         bus_before=w[10:19], bus_after=w[19:28], ri=w[28:30]))
    return dict(mailbox=mailbox, profile=profile, expected=expected, count=count, flags=flags,
                elapsed_count=elapsed, entries=dict(zip(ISSUERS, h[7:10])), refresh=h[10],
                initial=h[11:18], terminal=h[18:25], rows=rows)


def contrasts(packet):
    rows = {(r["visit"], r["issuer"], r["mode"], r["pairs"]): r["count"]
            for r in packet["rows"] if not r["faults"]}
    result = []
    for visit, issuer in product(range(2), ISSUERS):
        def stamps(mode):
            return tuple(rows.get((visit, issuer, mode, n)) for n in PAIRS)

        def slope(mode):
            _, short, long = stamps(mode)
            return long - short if short is not None and long is not None else None

        single, straight, bne = (slope(mode) for mode in MODES[:3])
        for mode in MODES:
            growth = slope(mode)
            if growth is None or single is None or straight is None or bne is None:
                continue
            first, short, long = stamps(mode)
            control = stamps("single")[0]
            result.append(dict(visit=visit, issuer=issuer, mode=mode, one_pair=first, at_32=short, at_64=long,
                               extra_32=growth, count_per_pair=growth / 32, minus_single=growth - single,
                               minus_straight=growth - straight, minus_bne=growth - bne,
                               one_pair_minus_single=first - control if first is not None and control is not None else None))
    return result


def span(values):
    return (min(values), max(values)) if values else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.packet:
        packet = decode(path.read_bytes())
        pairs = contrasts(packet)
        failed |= bool(packet["flags"]) or packet["count"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs)))
            continue
        print(f"{path}: {packet['count']}/{packet['expected']} flags {packet['flags']:#x}")
        for issuer, mode in product(ISSUERS, MODES):
            active = [r for r in pairs if (r["issuer"], r["mode"]) == (issuer, mode)]
            if not active:
                continue
            timing = {key: span([r[key] for r in active if r[key] is not None])
                      for key in ("at_32", "at_64", "extra_32", "minus_single", "minus_bne", "one_pair_minus_single")}
            print(f"  {issuer:6} {mode:10} {timing}")
        for row in packet["rows"]:
            if row["faults"]:
                print(f"  visit {row['visit']} {row['issuer']} {row['mode']} x{row['pairs']} "
                      f"faults {row['faults']:#x} witness {row['witness']:#x}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
