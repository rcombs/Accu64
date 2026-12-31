#!/usr/bin/env python3
"""Decode #1494 LCS1 external load-use and instruction-supply pairs."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s85I")
ROW = Struct(">23I")
ISSUERS = ("hot", "uncached", "sp", "cold")
ALU_CUTS = (0, 1, 2, 3, 5)
BRANCH_CUTS = (3, 5)
ALU_ROWS = len(ISSUERS) * len(ALU_CUTS) * 6 * 16
EXPECTED = ALU_ROWS + len(ISSUERS) * len(BRANCH_CUTS) * 6 * 8


def delta(n, base):
    return (n - base) & 0xffffffff


def case(cell):
    branch = cell >= ALU_ROWS
    if branch:
        cell -= ALU_ROWS
    cell, depends = divmod(cell, 2)
    cell, gap = (cell, 0) if branch else divmod(cell, 2)
    cell, store = divmod(cell, 2)
    cell, mapped = divmod(cell, 2)
    cell, phase = divmod(cell, 6)
    cuts = BRANCH_CUTS if branch else ALU_CUTS
    issuer, cut = divmod(cell, len(cuts))
    return (ISSUERS[issuer], cuts[cut], phase, bool(mapped), bool(store), gap,
            bool(depends), "branch" if branch else "alu")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated LCS1 header")
    h = HEADER.unpack_from(data)
    magic, version, flags, expected, complete, ram, revision, size, _, profile = h[:10]
    if (magic != b"LCS1" or version != 1 or profile not in (17, 18) or expected != EXPECTED
            or complete > expected or len(data) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid LCS1 packet size or selection")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1494, profile, "LCS1"):
        raise ValueError("LCS1 mailbox selection mismatch")
    origin = h[82]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, bad = w[:2]
        if cell != (i if profile == 17 else EXPECTED - 1 - i):
            raise ValueError(f"Unexpected LCS1 visit {i}")
        issuer, cut, phase, mapped, store, gap, depends, consumer = case(cell)
        bank, stamps, body = w[2:5], w[5:11], w[11:13]
        ordered, load, returned, fetched, consumed, prime, late, sink, refresh, entry = w[13:]
        half = delta(stamps[1], stamps[0]) - 1
        end_half = delta(stamps[4], stamps[3]) - 1
        if not bad and (half not in (0, 1) or end_half not in (0, 1)
                        or (2 * (delta(stamps[0], origin) % 3) + half) % 6 != phase):
            raise ValueError(f"Invalid LCS1 opening {i}")
        rows.append(dict(cell=cell, flags=bad, issuer=issuer, cut=cut, phase=phase,
                         mapped=mapped, store=store, gap=gap, depends=depends, consumer=consumer,
                         bank=bank, stamps=stamps, body=body, ordered=ordered, load=load, returned=returned,
                         fetched=fetched, consumed=consumed, prime=prime, late=late, sink=sink,
                         refresh=refresh, entry=entry, halves=(half, end_half),
                         age=(delta(stamps[0], bank[1]), delta(stamps[0], bank[0])),
                         clocks=2 * delta(stamps[3], stamps[0]) + end_half - half,
                         body_from_open=tuple(delta(t, stamps[0]) for t in body),
                         ordered_from_open=delta(ordered, stamps[0]), postread=delta(returned, load)))
    return dict(version=version, profile=profile, flags=flags, count=complete, revision=revision,
                ram=ram, code_bytes=size, preflight=h[10:28], postflight=h[28:46],
                opening=h[46:64], closing=h[64:82], origin=origin, restored=h[83],
                mask=h[84:86], mailbox=mailbox, rows=rows)


def compare(rows):
    groups = defaultdict(dict)
    keys = ("issuer", "cut", "phase", "mapped", "store", "gap", "consumer")
    for r in rows:
        if not r["flags"]:
            groups[tuple(r[n] for n in keys)][r["depends"]] = r
    for key, pair in groups.items():
        if len(pair) != 2:
            continue
        independent, dependent = (pair[x] for x in (False, True))
        a, b = independent["age"], dependent["age"]
        yield dict(zip(keys, key, strict=True),
                   bank_match=max(a[0], b[0]) <= min(a[1], b[1]),
                   dependent_minus_independent={
                       m: dependent[m] - independent[m] for m in ("clocks", "ordered_from_open", "postread")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(compare(packet["rows"]))
    if args.check:
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or any(r["flags"] for r in packet["rows"])
                or (mb and (mb["status"] or not passing_result(mb["result"])))
                or any(not c["bank_match"] for c in packet["contrasts"])):
            raise ValueError(f"LCS1 qualification failed with flags {packet['flags']:#x}")
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
