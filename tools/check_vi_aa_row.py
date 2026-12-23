#!/usr/bin/env python3
"""Decode #2475 VRD1 bank, prime and horizontal word-read comparisons."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_vi_aa_admission import delta
from scope_mailbox import decode as decode_mailbox

ID = 2475
HEADER = Struct(">24I")
ROW = Struct(">56I")
BANK = 0x10000
MODES = {1: "AA0", 2: "AA1", 4: "AA2", 5: "H closed", 6: "V empty"}
CASE_MODES = (6, 5, 4)
HORIZONTAL_MODES = (5, 1, 2, 4)
HORIZONTAL_STEPS = {768: (-12, -6, -2, 2, 6, 12), 896: (-12, -6, -2, 0, 2, 6, 12)}


def bracket(stamps, edge):
    half = delta(stamps[1], stamps[0]) - 1
    return [2 * delta(stamps[2], edge[1]) + half - 1, 2 * delta(stamps[2], edge[0]) + half]


def phase(stamps, origin):
    return 2 * (delta(stamps[2], origin) % 3) + delta(stamps[1], stamps[0]) - 1


def order(profile, cell, expected):
    cell, repeat = divmod(cell, 2)
    if profile == 4:
        cell, place = divmod(cell, 2)
        cell, late = divmod(cell, 2)
        mode, age = divmod(cell, 2)
        return CASE_MODES[mode], place, late, (368, 388)[age], repeat
    steps = HORIZONTAL_STEPS[expected]
    mode, age = divmod(cell, 8 * len(steps))
    window, step = divmod(age, len(steps))
    return HORIZONTAL_MODES[mode], 0, 0, 402 + 123 * window + steps[step], repeat


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated VRD1 header")
    h = HEADER.unpack_from(raw)
    keys = ("magic version profile stride expected count flags elapsed code load prime_load near far "
            "victim prime frame origin frame_expected frame_before frame_after")
    packet = dict(zip(keys.split(), h))
    profile, expected = packet["profile"], packet["expected"]
    if (packet["magic"], packet["version"], packet["stride"]) != (0x56524431, 1, ROW.size):
        raise ValueError("invalid VRD1 identity")
    if (profile != 4 and profile != 5 or profile == 4 and expected != 96
            or profile == 5 and expected not in HORIZONTAL_STEPS
            or packet["count"] > expected or len(raw) != HEADER.size + ROW.size * packet["count"]):
        raise ValueError("invalid VRD1 visit count")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, profile, 0):
        raise ValueError("VRD1 capture differs from the selected mailbox")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, mode, place, late, age, repeat, flags, control, h_start, v_start, tag0, tag1, clocks = w[:13]
        half = expected // 2
        cell = i if i < half else expected - 1 - i
        if visit != i // half or (mode, place, late, age, repeat) != order(profile, cell, expected):
            raise ValueError(f"unexpected VRD1 visit {i}")
        edge, stamps, prime_edge, prime_stamps = w[13:15], w[33:39], w[48:50], w[50:53]
        ri_before, ri_after, prime_ri = w[41:44], w[44:47], w[53:56]
        demand, prime = bracket(stamps[:3], edge), bracket(prime_stamps, prime_edge)
        observed = 2 * delta(stamps[3], stamps[2]) + delta(stamps[4], stamps[3]) - delta(stamps[1], stamps[0])
        if not flags and (observed != clocks or phase(stamps[:3], w[40]) != w[39]
                          or phase(prime_stamps, w[40]) != 0):
            raise ValueError(f"invalid VRD1 phase reconstruction at visit {i}")
        rows.append(dict(index=i, visit=visit, mode=MODES[mode], place=("near", "far")[place], late=bool(late),
                         age=age, repeat=repeat, control=control, h=h_start, v=v_start,
                         tags=[tag0, tag1], clocks=clocks, flags=flags, origin=w[40], phase=w[39],
                         beam=w[27:30], value=w[23], edge=edge, stamps=stamps, opening=demand,
                         close=bracket(stamps[3:], edge), prime=w[30:33], prime_edge=prime_edge,
                         prime_open=prime, prime_stamps=prime_stamps, prime_ri=prime_ri,
                         ri_before=ri_before, ri_after=ri_after, bank=int(bool(ri_before[1] & BANK)),
                         prime_bank=int(bool(prime_ri[1] & BANK))))
    return dict(packet, rows=rows, video=h[20:], mailbox=mailbox)


def intersect(a, b):
    overlap = [max(a[0], b[0]), min(a[1], b[1])]
    return overlap if overlap[0] <= overlap[1] else None


def contrast(row, control):
    opening = intersect(row["opening"], control["opening"])
    prime = intersect(row["prime_open"], control["prime_open"])
    if opening is None or prime is None or row["phase"] != control["phase"]:
        return None
    return dict(row=row["index"], control=control["index"], visit=row["visit"], phase=row["phase"],
                bank=row["bank"], same_prime_bank=row["prime_bank"] == control["prime_bank"],
                mode=row["mode"], base_mode=control["mode"], place=row["place"], late=row["late"],
                age=row["age"], opening=opening, prime_opening=prime,
                clocks=row["clocks"], control_clocks=control["clocks"], excess=row["clocks"] - control["clocks"])


def comparisons(packet):
    rows = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"]:
            key = tuple(row[field] for field in ("visit", "mode", "place", "late", "age", "bank"))
            rows[key].append(row)
    records = defaultdict(list)
    for key, candidates in rows.items():
        visit, mode, place, late, age, bank = key
        references = {}
        if packet["profile"] == 4:
            if place == "near":
                references["placement"] = (visit, mode, "far", late, age, bank)
            if mode != "V empty":
                references["vertical"] = (visit, "V empty", place, late, age, bank)
            if late:
                references["prime_time"] = (visit, mode, place, False, age, bank)
        elif mode != "H closed":
            references["horizontal"] = (visit, "H closed", place, late, age, bank)
        for name, reference in references.items():
            for row in candidates:
                for base in rows.get(reference, []):
                    pair = contrast(row, base)
                    if pair:
                        records[name].append(pair)
    return dict(records)


def passed(packet):
    mailbox = packet["mailbox"]
    valid_result = True
    if mailbox:
        kind, measured, low, high = mailbox["result"]
        valid_result = (kind == 1 and measured == low == high) or (kind in (3, 8) and low <= measured <= high)
    return (packet["count"] == packet["expected"] and not packet["flags"]
            and packet["frame_before"] == packet["frame_after"] == packet["frame_expected"]
            and valid_result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (ValueError, OSError) as error:
        parser.error(str(error))
    pairs = comparisons(packet)
    print(f"VRD1 parameter {packet['profile']} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    if packet["profile"] == 4:
        for mode in MODES.values():
            for place in ("near", "far"):
                for late in (False, True):
                    rows = [r for r in packet["rows"] if (r["mode"], r["place"], r["late"]) == (mode, place, late)]
                    if rows:
                        print(mode, place, "late" if late else "early", dict(Counter(r["clocks"] for r in rows)))
    else:
        print("   Age     H closed          AA0          AA1          AA2")
        for age in sorted({r["age"] for r in packet["rows"]}):
            spans = [sorted({r["clocks"] for r in packet["rows"] if r["age"] == age and r["mode"] == mode})
                     for mode in ("H closed", "AA0", "AA1", "AA2")]
            print(f"{age:6} " + " ".join((f"{min(s)}..{max(s)}" if s else "-").rjust(12) for s in spans))
    for name, records in pairs.items():
        print(name, len(records), "matched pairs across", len({pair["row"] for pair in records}), "visits")
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, comparisons=pairs), separators=(",", ":")) + "\n")
    return int(args.check and not passed(packet))


if __name__ == "__main__":
    raise SystemExit(main())
