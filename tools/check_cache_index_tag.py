#!/usr/bin/env python3
"""Decode CST1 indexed tag and invalidate timing by CPU issuer."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">4s8I")
BUS = struct.Struct(">13I")
SAMPLE = struct.Struct(">272I")
BUS_FIELDS = ("control", "h_start", "v_start", "current", "sp_status", "sp_full", "sp_busy",
              "ai_status", "ai_len", "dp_status", "pi_status", "si_status", "ri")
ISSUERS = ("dmem", "cached")
OPS = ("sham", "store", "invalidate")
LENGTHS = (1, 32, 128)
VISITS = 2
ARMS = VISITS * len(ISSUERS) * 2 * len(LENGTHS) * len(OPS)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["status"] or mailbox["raw_magic"] != "CST1":
            raise ValueError("expected a CST1 scope mailbox")
    offset = HEADER.size + 2 * BUS.size
    if len(raw) != offset + ARMS * SAMPLE.size:
        raise ValueError("invalid CST1 packet size")
    magic, version, stride, complete, flags, cached, dmem, saved_lo, saved_hi = HEADER.unpack_from(raw)
    if (magic, version, stride) != (b"CST1", 1, SAMPLE.size) or complete > ARMS:
        raise ValueError("invalid CST1 header")
    samples = iter(SAMPLE.iter_unpack(raw[offset:]))
    pairs = []
    for visit in range(VISITS):
        for issuer in ISSUERS:
            for cache in ("i", "d"):
                for length in LENGTHS:
                    observations = {}
                    for op in OPS:
                        s = next(samples)
                        observations[op] = dict(
                            entry=s[0], opcode_pc=s[0] + 4, first=s[1], last=s[2], stride=s[3],
                            count=[s[4], s[5]], elapsed=(s[5] - s[4]) & 0xffffffff,
                            cursor=s[6], flags=s[7], code_before=s[8:10], code_after=s[10:12],
                            before=s[12:14 + length], after=s[142:144 + length],
                        )
                    sham = observations["sham"]["elapsed"]
                    deltas = {op: observations[op]["elapsed"] - sham for op in OPS[1:]}
                    pairs.append(dict(visit=visit, issuer=issuer, cache=cache, lines=length,
                                      observations=observations, deltas=deltas,
                                      delta_bounds={op: [x - 1, x + 1] for op, x in deltas.items()}))
    slopes = []
    for i in range(0, len(pairs), len(LENGTHS)):
        short, long = pairs[i + 1:i + 3]
        deltas = {op: long["deltas"][op] - short["deltas"][op] for op in OPS[1:]}
        slopes.append(dict(
            visit=short["visit"], issuer=short["issuer"], cache=short["cache"],
            added_lines=long["lines"] - short["lines"],
            delta_count=deltas,
            delta_count_bounds={op: [count - 2, count + 2] for op, count in deltas.items()},
        ))
    before, after = (dict(zip(BUS_FIELDS, BUS.unpack_from(raw, i), strict=True))
                     for i in (HEADER.size, HEADER.size + BUS.size))
    return dict(scope="CST1", mailbox=mailbox, complete=complete, flags=flags, cached=cached, dmem=dmem,
                saved_tag=[saved_lo, saved_hi], before=before, after=after, pairs=pairs, slopes=slopes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--summary", action="store_true", help="Show matched intervals and flags in Count")
    args = parser.parse_args()
    results = {str(path): decode(path.read_bytes()) for path in args.packet}
    if not args.summary:
        print(json.dumps(results, indent=2))
        return
    for name, p in results.items():
        print(f"{name}   {p['complete']}/{ARMS} visits   flags {p['flags']:#x}")
        print("Visit / issuer / cache / lines   Sham/Store/Invalidate   Store−sham / Invalidate−sham   Flags")
        for entry in p["pairs"]:
            observations = entry["observations"]
            elapsed = "/".join(str(observations[op]["elapsed"]) for op in OPS)
            flags = "/".join(hex(observations[op]["flags"]) for op in OPS)
            print(f"{entry['visit']} {entry['issuer']:6} {entry['cache']} {entry['lines']:3}  "
                  f"{elapsed:17}  {entry['deltas']['store']:+5} {entry['deltas']['invalidate']:+5}   {flags}")


if __name__ == "__main__":
    main()
