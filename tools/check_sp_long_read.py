#!/usr/bin/env python3
"""Decode LRP1 halted SP read timing and matched packet/page contrasts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID = 2536
HEADER = Struct(">18I")
ROW = Struct(">40I")
OBSERVERS = ("busy", "cursor", "sparse")
OFFSETS = (0, 8, 128)


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def difference(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def bracket(lo, hi, origin):
    return [delta(lo, origin), delta(hi, origin)]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short LRP1 header")
    (magic, version, argument, stride, complete, expected, flags, elapsed,
     source, local, issue, tap, ri, control, h_start, v_start, pc, _) = HEADER.unpack_from(raw)
    if (magic != 0x4C525031 or version not in (1, 2) or stride != ROW.size or argument not in (0, 1, 2)
            or expected != (96 if argument else 30) or complete > expected
            or len(raw) != HEADER.size + complete * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, argument))):
        raise ValueError("invalid LRP1 packet")
    rows = []
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, profile, observer, address, width, count, skip, end, ri0, ri1, problems, errors,
         descriptor, reg, period, start, limit, mask, terminal, edge_lo, edge_hi, offer_lo, offer_hi,
         prev_lo, prev_val, prev_hi, post_lo, post_val, post_hi, done,
         mem, dram, rd_len, wr_len, status, mi, sp_pc, local_hash, first, last) = row
        if visit > 1 or profile > 15 or observer >= len(OBSERVERS):
            raise ValueError("invalid LRP1 visit identity")
        opening = [delta(offer_lo, edge_hi), delta(offer_lo, edge_lo)]
        found = bool(done & 1)
        previous = bool(done & 2) if version == 2 else bool(prev_hi)
        duration = [delta(prev_lo, offer_hi), delta(post_hi, offer_lo)] if found and previous else None
        rows.append(dict(
            visit=visit, profile=profile, observer=OBSERVERS[observer], source=address,
            width=width, rows=count, skip=skip, end=end, ri=[ri0, ri1], flags=problems, errors=errors,
            descriptor=descriptor, register=reg, period=period, start=start, limit=limit, mask=mask,
            terminal=terminal, edge=[edge_lo, edge_hi], offer=[offer_lo, offer_hi], opening=opening,
            previous=[prev_lo, prev_val, prev_hi], found=[post_lo, post_val, post_hi],
            previous_age=bracket(prev_lo, prev_hi, offer_lo) if previous else None,
            found_age=bracket(post_lo, post_hi, offer_lo) if found else None,
            duration=duration, done=found,
            settled=dict(mem=mem, dram=dram, rd_len=rd_len, wr_len=wr_len, status=status, mi=mi, pc=sp_pc),
            local_hash=local_hash, first_word=first, last_word=last,
        ))
    return dict(version=version, argument=argument, complete=complete, expected=expected, flags=flags, elapsed=elapsed,
                source=source, local=local, pcs=dict(issue=issue, tap=tap), ri=ri,
                video=[control, h_start, v_start], pc=pc, rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        raise ValueError(f"LRP1 flags {packet['flags']:#x}, "
                         f"{packet['complete']}/{packet['expected']} visits")
    if packet["argument"]:
        arms = [(p, observer) for p in range(16) for observer in OBSERVERS]
    else:
        arms = [(p, "busy") for p in range(12)] + [(p, "cursor") for p in range(9, 12)]
    visits = (1, 0) if packet["argument"] == 2 else (0, 1)
    sequence = ((visit, *arm) for visit in visits for arm in (reversed(arms) if visit else arms))
    for row, identity in zip(packet["rows"], sequence, strict=True):
        if ((row["visit"], row["profile"], row["observer"]) != identity or row["flags"] or
                not row["done"] or row["duration"] is None):
            raise ValueError(f"bad LRP1 visit {identity}")


def hypotheses(row):
    """Count parcels when each descriptor row restarts a 128-byte stream."""
    address = row["source"]
    packets = turns = 0
    last_page = address & ~2047
    for _ in range(row["rows"]):
        remaining = row["width"]
        while remaining:
            page = address & ~2047
            turns += page != last_page
            last_page = page
            parcel = min(128, remaining, 2048 - address % 2048)
            packets += 1
            remaining -= parcel
            address += parcel
        address += row["skip"]
    return dict(packets=packets, page_changes=turns)


def contrasts(packet):
    rows = {(r["visit"], r["profile"], r["observer"]): r for r in packet["rows"]
            if r["duration"] is not None and not (r["flags"] & 31)}
    terms = []

    def compare(name, pairs):
        group = [rows.get(key) for key, _ in pairs]
        if any(r is None for r in group):
            return
        lo = max(r["opening"][0] for r in group)
        hi = min(r["opening"][1] for r in group)
        negative = [r["duration"] for r, (_, sign) in zip(group, pairs) if sign < 0]
        positive = [r["duration"] for r, (_, sign) in zip(group, pairs) if sign > 0]
        span = difference([sum(x[i] for x in positive) for i in range(2)],
                          [sum(x[i] for x in negative) for i in range(2)])
        terms.append(dict(name=name, visit=pairs[0][0][0], terms=[list(key[1:]) + [sign] for key, sign in pairs],
                          opening_intersection=[lo, hi] if lo <= hi else None, signed_count=span))

    for visit in range(2):
        for profile in range(16):
            for observer in ("cursor", "sparse"):
                compare(f"{observer}-minus-busy", [((visit, profile, observer), 1), ((visit, profile, "busy"), -1)])
        for observer in OBSERVERS:
            for start in range(0, 15, 3):
                for offset in (1, 2):
                    compare(f"+{OFFSETS[offset]}-minus-aligned", [
                        ((visit, start + offset, observer), 1), ((visit, start, observer), -1)])
                compare("+8-minus-+128", [((visit, start + 1, observer), 1), ((visit, start + 2, observer), -1)])
            for offset in range(3):
                compare("4096x32-minus-2048x64", [
                    ((visit, 12 + offset, observer), 1), ((visit, 3 + offset, observer), -1)])
                for start in (0, 6):
                    compare("64-minus-8-rows", [
                        ((visit, start + 3 + offset, observer), 1), ((visit, start + offset, observer), -1)])
            for start in (0, 6):
                compare("64-minus-8-extra-split-cost", [
                    ((visit, start + 4, observer), 1), ((visit, start + 5, observer), -1),
                    ((visit, start + 1, observer), -1), ((visit, start + 2, observer), 1)])
    return terms


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    for row in packet["rows"]:
        row["row_restart_hypothesis"] = hypotheses(row)
    packet["contrasts"] = contrasts(packet)
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
