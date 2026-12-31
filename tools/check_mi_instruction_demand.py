#!/usr/bin/env python3
"""Decode the #2504 MFD1 instruction-demand clock and tag witnesses."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode

HEADER = struct.Struct(">4s11I")
ROW = struct.Struct(">40I")
ISSUERS = {0: "dmem", 2: "cached", 3: "uncached-ram"}
TARGETS = ("sp-scratch", "mi-version")
COMMANDS = {2: "mask", 4: "alu"}
CONSUMERS = {3: "immediate", 7: "unused", 8: "no-lw"}
CUTS = {0: "first", 2: "restore"}
SITES = ("body", "successor", "load")


def read(path):
    raw = path.read_bytes()
    mailbox = None
    if not raw.startswith(b"MFD1"):
        mailbox, raw = decode(raw)
        if mailbox["id"] != 2504:
            raise ValueError("expected a #2504 mailbox")
    return dict(path=str(path), mailbox=mailbox, **decode_packet(raw))


def decode_packet(raw, *, family=False):
    magic, version, profile, flags, expected, visits, origin, ri, *words = HEADER.unpack_from(raw)
    if (magic, version) != (b"MFD1", 1) or profile not in (17, 18, 19):
        raise ValueError("invalid MFD1 header")
    compact_sizes = (12, 24)  # The longer compact scope was used during calibration.
    sizes = (24, 144) if family else (compact_sizes if profile == 19 else (1488,))
    if ((family and profile != 19) or expected not in sizes or visits > expected or
            len(raw) != HEADER.size + visits * ROW.size):
        raise ValueError("invalid MFD1 packet size")

    rows = []
    controls = {}
    arms = {}
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        issuer, phase, gap, command, observer, consumer, cut, bad = w[:8]
        site, cold, entry, line, tag_before, tag_after = w[34:]
        if (issuer not in ISSUERS or phase >= 6 or gap > 2 or command not in COMMANDS or observer >= len(TARGETS)
                or consumer not in CONSUMERS or cut not in CUTS or site >= len(SITES) or cold > 1):
            raise ValueError("invalid MFD1 arm")
        key = issuer, phase, gap, observer, consumer, cut, site, cold
        if (*key, command) in arms:
            raise ValueError("duplicate MFD1 arm")
        release_half = (w[16] - w[15] - 1) & 0xffffffff
        close_half = (w[18] - w[17] - 1) & 0xffffffff
        end_tick = (w[17] - w[15]) & 0xffffffff
        first_clock = 2 * ((w[20] - w[15]) & 0xffffffff) - release_half
        row = dict(issuer=ISSUERS[issuer], phase=phase, gap=gap, command=COMMANDS[command],
                   observer=TARGETS[observer], consumer=CONSUMERS[consumer], cut=CUTS[cut], flags=bad,
                   bank=w[9:12], opening=w[12:15], release=w[15:17], close=w[17:20], first=w[20],
                   first_clocks=[first_clock, first_clock + 1], ordered=w[22] if cut == 2 else None,
                   values=w[23:25], local=w[26], ram=w[27], mask=w[28:30], mi=w[30:32], clocks=w[32],
                   outer=w[33], site=SITES[site], cold=bool(cold), entry=entry, line=line,
                   tag_before=tag_before, tag_after=tag_after, restore_word=w[25] if cut == 2 else None,
                   bank_age=[(w[15] - b) & 0xffffffff for b in (w[10], w[9])],
                   phase_valid=(release_half in (0, 1) and close_half in (0, 1) and
                                (w[19] - w[17]) & 0xffffffff == 3 and
                                (2 * ((w[15] - origin) & 0xffffffff) + release_half) % 6 == phase and
                                2 * end_tick + close_half - release_half == w[32]))
        rows.append((key, row))
        arms[(*key, command)] = row
        if command == 4:
            controls[key] = row
    for key, row in rows:
        reference = controls.get(key)
        if reference and row["command"] == "mask" and not ((row["flags"] | reference["flags"]) & ~16):
            row["alu"] = reference["clocks"]
            row["excess"] = row["clocks"] - reference["clocks"]
        if row["cold"]:
            warm = arms.get((*key[:-1], 0, 2 if row["command"] == "mask" else 4))
            if warm and not ((row["flags"] | warm["flags"]) & ~16):
                row["warm"] = warm["clocks"]
                row["refill_excess"] = row["clocks"] - warm["clocks"]
    return dict(profile=profile, flags=flags, expected=expected,
                visits=visits, origin=origin, ri=ri, targets=words[:2], values=words[2:], rows=[r for _, r in rows])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    args = parser.parse_args()
    print(json.dumps([read(path) for path in args.packets], indent=2))


if __name__ == "__main__":
    main()
