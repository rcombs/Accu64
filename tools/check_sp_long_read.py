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
ROW_ABSOLUTE = Struct(">42Ii")
OBSERVERS = ("busy", "cursor", "sparse")
OFFSETS = (0, 8, 128)
FRAGMENT_SKIPS = (0, 8, 128, 2048, 3968, 4080, 4088)
FRAGMENT_FIRST = 16
HALF_FIRST = FRAGMENT_FIRST + 2 * len(FRAGMENT_SKIPS)
HALF_OFFSETS = (56, 64, 72)


def profiles(argument):
    if argument == 5:
        return range(HALF_FIRST, HALF_FIRST + len(HALF_OFFSETS))
    if argument in (3, 4):
        return range(FRAGMENT_FIRST, FRAGMENT_FIRST + 2 * len(FRAGMENT_SKIPS))
    return range(16)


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
    matrix = profiles(argument)
    layout = ROW_ABSOLUTE if version == 3 else ROW
    visits = len(HALF_OFFSETS) * 2 if argument == 5 else len(matrix) * len(OBSERVERS) * 2 if argument else 30
    if (magic != 0x4C525031 or version not in (1, 2, 3) or stride != layout.size or argument not in (0, 1, 2, 3, 4, 5)
            or expected != visits or complete > expected
            or len(raw) != HEADER.size + complete * stride
            or (mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, argument))):
        raise ValueError("invalid LRP1 packet")
    rows = []
    for row in layout.iter_unpack(raw[HEADER.size:]):
        (visit, profile, observer, address, width, count, skip, end, ri0, ri1, problems, errors,
         descriptor, reg, period, start, limit, mask, terminal, edge_lo, edge_hi, offer_lo, offer_hi,
         prev_lo, prev_val, prev_hi, post_lo, post_val, post_hi, done,
         mem, dram, rd_len, wr_len, status, mi, sp_pc, local_hash, first, last, *absolute) = row
        if visit > 1 or profile not in matrix or observer >= len(OBSERVERS):
            raise ValueError("invalid LRP1 visit identity")
        opening = [delta(offer_lo, edge_hi), delta(offer_lo, edge_lo)]
        found = bool(done & 1)
        previous = bool(done & 2) if version >= 2 else bool(prev_hi)
        duration = [delta(prev_lo, offer_hi), delta(post_hi, offer_lo)] if found and previous else None
        rows.append(dict(
            visit=visit, profile=profile, observer=OBSERVERS[observer], source=address,
            width=width, rows=count, skip=skip, end=end, ri=[ri0, ri1], flags=problems, errors=errors,
            descriptor=descriptor, register=reg, period=period, start=start, limit=limit, mask=mask,
            terminal=terminal, edge=[edge_lo, edge_hi], offer=[offer_lo, offer_hi], opening=opening,
            previous=[prev_lo, prev_val, prev_hi], found=[post_lo, post_val, post_hi],
            previous_age=bracket(prev_lo, prev_hi, offer_lo) if previous else None,
            found_age=bracket(post_lo, post_hi, offer_lo) if found else None,
            terminal_gap=end - prev_val if observer == 1 and previous else None,
            duration=duration, done=found,
            settled=dict(mem=mem, dram=dram, rd_len=rd_len, wr_len=wr_len, status=status, mi=mi, pc=sp_pc),
            local_hash=local_hash, first_word=first, last_word=last,
        ))
        if absolute:
            lo, hi, error = absolute
            rows[-1]["absolute_band"] = [lo, hi] if hi else None
            rows[-1]["absolute_error"] = error if hi else None
    return dict(version=version, argument=argument, complete=complete, expected=expected, flags=flags, elapsed=elapsed,
                source=source, local=local, pcs=dict(issue=issue, tap=tap), ri=ri,
                video=[control, h_start, v_start], pc=pc, rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        raise ValueError(f"LRP1 flags {packet['flags']:#x}, "
                         f"{packet['complete']}/{packet['expected']} visits")
    if packet["argument"] == 5:
        arms = [(p, "busy") for p in profiles(5)]
    elif packet["argument"]:
        arms = [(p, observer) for p in profiles(packet["argument"]) for observer in OBSERVERS]
    else:
        arms = [(p, "busy") for p in range(12)] + [(p, "cursor") for p in range(9, 12)]
    visits = (1, 0) if packet["argument"] in (2, 4) else (0, 1)
    sequence = ((visit, *arm) for visit in visits for arm in (reversed(arms) if visit else arms))
    for row, identity in zip(packet["rows"], sequence, strict=True):
        if ((row["visit"], row["profile"], row["observer"]) != identity or row["flags"] or
                not row["done"] or row["duration"] is None):
            raise ValueError(f"bad LRP1 visit {identity}")
        if packet["version"] >= 3:
            graded = (packet["argument"] < 3 or row["observer"] == "busy" or
                      (row["rows"] == 256 and row["observer"] == "cursor"))
            if bool(row["absolute_band"]) != graded or row["absolute_error"]:
                raise ValueError(f"bad absolute grade for {identity}")
        if packet["argument"] in (3, 4):
            index = row["profile"] - FRAGMENT_FIRST
            count = 64 if index < len(FRAGMENT_SKIPS) else 256
            skip = FRAGMENT_SKIPS[index % len(FRAGMENT_SKIPS)]
            if (row["source"], row["width"], row["rows"], row["skip"]) != (0x400000, 4096, count, skip):
                raise ValueError(f"bad fragment geometry for {identity}")
        if packet["argument"] == 5:
            source = packet["source"] + HALF_OFFSETS[row["profile"] - HALF_FIRST]
            if (row["source"], row["width"], row["rows"], row["skip"]) != (source, 4096, 64, 0):
                raise ValueError(f"bad half-packet geometry for {identity}")


def hypotheses(row):
    """Count parcels when each descriptor row restarts a 128-byte stream."""
    address = row["source"]
    packets = turns = shorts = boundaries = unaligned = 0
    last_page = address & ~2047
    for _ in range(row["rows"]):
        remaining = row["width"]
        unaligned += bool(address % 128)
        while remaining:
            page = address & ~2047
            turns += page != last_page
            last_page = page
            room = 2048 - address % 2048
            parcel = min(128, remaining, room)
            packets += 1
            shorts += parcel < 128
            boundaries += room < min(128, remaining)
            remaining -= parcel
            address += parcel
        address += row["skip"]
    return dict(packets=packets, page_changes=turns, short_parcels=shorts, page_clips=boundaries,
                unaligned_row_starts=unaligned)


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
        if packet["argument"] == 5:
            for neighbor in (0, 2):
                compare(f"+{HALF_OFFSETS[neighbor]}-minus-+64", [((visit, HALF_FIRST + neighbor, "busy"), 1),
                                                              ((visit, HALF_FIRST + 1, "busy"), -1)])
            continue
        for profile in profiles(packet["argument"]):
            for observer in ("cursor", "sparse"):
                compare(f"{observer}-minus-busy", [((visit, profile, observer), 1), ((visit, profile, "busy"), -1)])
        if packet["argument"] in (3, 4):
            fragment_contrasts(visit, compare)
            continue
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


def fragment_contrasts(visit, compare):
    short = FRAGMENT_FIRST
    long = short + len(FRAGMENT_SKIPS)
    for observer in OBSERVERS:
        for index, skip in enumerate(FRAGMENT_SKIPS):
            for count, base in ((64, short), (256, long)):
                if index:
                    compare(f"{count}-rows-skip-{skip}-minus-packed",
                            [((visit, base + index, observer), 1), ((visit, base, observer), -1)])
            compare(f"skip-{skip}-256-minus-64-rows",
                    [((visit, long + index, observer), 1), ((visit, short + index, observer), -1)])
            if index:
                compare(f"skip-{skip}-added-rows-excess-over-packed",
                        [((visit, long + index, observer), 1), ((visit, long, observer), -1),
                         ((visit, short + index, observer), -1), ((visit, short, observer), 1)])
        for count, base in ((64, short), (256, long)):
            for high, low in ((4088, 8), (4080, 4088), (3968, 128)):
                compare(f"{count}-rows-skip-{high}-minus-{low}", [
                    ((visit, base + FRAGMENT_SKIPS.index(high), observer), 1),
                    ((visit, base + FRAGMENT_SKIPS.index(low), observer), -1)])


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
