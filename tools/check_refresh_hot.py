#!/usr/bin/env python3
"""Decode the #1205 resident-ring timing, placement, and BANK witnesses."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s18I")
VISIT = Struct(">19I")
BANK = 0x10000
MASK = 0xffffffff
OBSERVERS = ("RI_REFRESH", "cached")
OFFSETS = (0, 2, 8, 11, 12, 15)


def elapsed(end, start):
    return (end - start) & MASK


def signed(word):
    return word if word < 0x80000000 else word - 0x100000000


def decode(data):
    mailbox = None
    if data[:4] != b"RHC1":
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 1205 or mailbox["status"]:
            raise ValueError("expected a successful #1205 mailbox export")
    (magic, version, profile, count, stride, cohort, origin, valid, ring, code,
     turn, port, *video) = HEADER.unpack_from(data)
    if (magic != b"RHC1" or version not in (1, 2) or stride != VISIT.size or profile > 2 or
            len(data) != HEADER.size + stride * count or port - turn != 32):
        raise ValueError("invalid RHC1 packet geometry")
    rows = []
    for index, words in enumerate(VISIT.iter_unpack(data[HEADER.size:])):
        (trips, pre, opening, closing, after, post_lo, post_hi, post, transitions, first,
         last, pointer, slot, automatic, observer, edge_lo, edge_hi, clocks, flags) = words
        open_spacing = elapsed(opening, pre)
        close_spacing = elapsed(after, closing)
        halves = (2 - open_spacing, close_spacing - 1)
        count_ticks = elapsed(closing, opening)
        phase = (2 * (elapsed(opening, origin) % 3) + halves[0]) % 6 if valid else None
        age = (elapsed(opening, edge_hi), elapsed(opening, edge_lo))
        post_age = (elapsed(post_lo, edge_hi), elapsed(post_hi, edge_lo))
        # At the accelerated H total, the measured line is about 986
        # Count. Allow 984–988 and require the whole post bracket to
        # precede the next following opportunity.
        n = age[0] // 988 + 1
        missed = (observer == 0 and automatic and not transitions and not ((first ^ post) & BANK)
                  and age[1] + 32 < n * 984 and post_age[0] > n * 988 + 24 and post_age[1] < (n + 1) * 984 - 24)
        rows.append(dict(index=index, trips=trips, scheduled_offset=slot, automatic=bool(automatic),
                         observer=OBSERVERS[observer], open=[pre, opening], close=[closing, after],
                         halves=halves, count=count_ticks, clocks=clocks, dpc_phase=phase,
                         edge=[edge_lo, edge_hi], age=age, post_age=post_age, post=[post_lo, post_hi, post],
                         first=first, last=last, bank_transitions=transitions, pointer=pointer,
                         missed_opportunity=bool(missed), flags=flags))
    return dict(mailbox=mailbox, version=version, profile=profile, cohort=cohort, origin=origin if valid else None,
                ring=ring, code=code, turn_pc=turn, port_pc=port, rows=rows,
                video=dict(zip(("CONTROL", "CURRENT", "V_SYNC", "H_SYNC", "LEAP", "H_START", "V_START"), video)))


def summarize(packet):
    rows = packet["rows"]
    pairs = []
    for a, b in zip(rows[::2], rows[1::2]):
        if ((a["trips"], a["observer"], a["scheduled_offset"]) !=
                (b["trips"], b["observer"], b["scheduled_offset"])) or a["automatic"] == b["automatic"]:
            raise ValueError(f"rows {a['index']} and {b['index']} do not form a reciprocal pair")
        on, off = (a, b) if a["automatic"] else (b, a)
        pairs.append(dict(trips=on["trips"], observer=on["observer"], offset=on["scheduled_offset"],
                          on=on["index"], off=off["index"],
                          same_phase=on["dpc_phase"] is not None and on["dpc_phase"] == off["dpc_phase"],
                          age_overlap=max(on["age"][0], off["age"][0]) <= min(on["age"][1], off["age"][1]),
                          count=on["count"] - off["count"], clocks=on["clocks"] - off["clocks"]))
    variants = defaultdict(Counter)
    for r in rows:
        variants[r["trips"], r["observer"], r["automatic"]][r["clocks"]] += 1
    return dict(pairs=pairs,
                clocks=[dict(trips=n, observer=arm, automatic=enabled, values=dict(values))
                        for (n, arm, enabled), values in sorted(variants.items())],
                missed=[r["index"] for r in rows if r["missed_opportunity"]])


def check(packet):
    for r in packet["rows"]:
        first, last = r["halves"]
        if r["flags"] or first not in (0, 1) or last not in (0, 1) or 2 * r["count"] + last - first != r["clocks"]:
            raise ValueError(f"invalid measured interval in row {r['index']}")
        if r["pointer"] != packet["ring"] + (r["trips"] * 128) % 1024:
            raise ValueError(f"invalid ring pointer in row {r['index']}")
        if r["observer"] == "cached" and r["clocks"] != 25 * r["trips"] + 8:
            raise ValueError(f"non-resident timing in row {r['index']}")
        if ((packet["profile"] or r["observer"] == "cached") and packet["version"] == 2 and
                r["dpc_phase"] is not None and OFFSETS[r["dpc_phase"]] != r["scheduled_offset"]):
            raise ValueError(f"unmatched DPC-relative phase in row {r['index']}")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        passed = (kind == 1 and value == lo == hi or kind == 8 and signed(lo) <= signed(value) <= signed(hi))
        if not passed or not packet["rows"]:
            raise ValueError("ROM did not pass #1205")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require the ROM result and each recorded interval")
    parser.add_argument("--json", type=Path, help="write raw openings, signed pairs and BANK analysis")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    summary = summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(dict(packet, summary=summary), indent=2) + "\n")
    print(f"RHC1 profile {packet['profile']}, {len(packet['rows'])} visits, {len(summary['missed'])} missed opportunities")
    for observer in OBSERVERS:
        full = [p for p in summary["pairs"] if p["observer"] == observer and p["trips"] == 256]
        if full:
            print(f"{observer} full-ring enabled minus disabled Count "
                  f"{min(x['count'] for x in full):+}…{max(x['count'] for x in full):+}")
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
