#!/usr/bin/env python3
"""Decode #2475 VRD1 bank, prime and horizontal word-read comparisons."""

import argparse
from collections import Counter, defaultdict
from itertools import permutations
import json
from pathlib import Path
from struct import Struct

from check_vi_aa_admission import delta
from scope_mailbox import decode as decode_mailbox

ID = 2475
HEADER = Struct(">24I")
ROW = Struct(">56I")
BANK = 0x10000
MODES = {0: "H closed", 1: "AA0", 2: "AA1", 4: "AA2", 5: "H closed", 6: "V empty"}
CASE_MODES = (6, 5, 4)
HORIZONTAL_MODES = (5, 1, 2, 4)
HORIZONTAL_STEPS = {
    768: (-12, -6, -2, 2, 6, 12),
    896: (-12, -6, -2, 0, 2, 6, 12),
    1024: (-12, -6, -2, -1, 0, 2, 6, 12),
}
HORIZONTAL_FAILURES = {
    0x100: "missing active fetch window",
    0x200: "unexpected stall in a quiet cut",
    0x400: "bad plateau latency or release",
}
DEMAND_MODES = {0x30: (0, 1), 0x31: (5, 4)}
DEMAND_PLACES = {0x680000: "same-bank", 0x780000: "other-bank", 0x480000: "other-device"}
DEMAND_AGES = (384, 388, 392, 394, 395, 396, 397, 398, 399, 400, 401, 402, 403, 404, 406, 408, 410,
               412, 415, 418, 422, 428, 438)
DEMAND_COUNT = 16 * len(DEMAND_PLACES) * len(DEMAND_AGES)
TAP_AGES = (388, 401, 404, 408, 412, 415, 1140, 1146)
TAP_PROFILES = {0x32: ((0, 1), 128, TAP_AGES), 0x33: ((5, 4), 128, TAP_AGES),
                0x34: ((0, 1), 32, (401, 408))}


def bracket(stamps, edge, endpoint=2):
    half = delta(stamps[1], stamps[0]) - 1
    stamp = stamps[endpoint]
    return [2 * delta(stamp, edge[1]) + half - 1, 2 * delta(stamp, edge[0]) + half]


def phase(stamps, origin):
    return 2 * (delta(stamps[2], origin) % 3) + delta(stamps[1], stamps[0]) - 1


def order(profile, cell, expected):
    cell, repeat = divmod(cell, 2)
    if profile in TAP_PROFILES:
        modes, step, ages = TAP_PROFILES[profile]
        cell, age = divmod(cell, len(ages))
        offset, mode = divmod(cell, 2)
        return modes[mode], 0x480000, offset * step, ages[age], repeat
    if profile in DEMAND_MODES:
        cell, age = divmod(cell, len(DEMAND_AGES))
        cell, mode = divmod(cell, 2)
        cached, place = divmod(cell, len(DEMAND_PLACES))
        return DEMAND_MODES[profile][mode], tuple(DEMAND_PLACES)[place], cached, DEMAND_AGES[age], repeat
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
    demand_profile = profile in DEMAND_MODES
    tap_profile = profile in TAP_PROFILES
    version = 3 if tap_profile else 2 if demand_profile else 1
    if (packet["magic"], packet["version"], packet["stride"]) != (0x56524431, version, ROW.size):
        raise ValueError("invalid VRD1 identity")
    if (profile not in (4, 5, *DEMAND_MODES, *TAP_PROFILES) or profile == 4 and expected != 96
            or profile == 5 and expected not in HORIZONTAL_STEPS
            or demand_profile and expected != DEMAND_COUNT
            or tap_profile and expected != 8 * (2048 // TAP_PROFILES[profile][1]) * len(TAP_PROFILES[profile][2])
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
        opening, prime = bracket(stamps[:3], edge), bracket(prime_stamps, prime_edge)
        observed = 2 * delta(stamps[3], stamps[2]) + delta(stamps[4], stamps[3]) - delta(stamps[1], stamps[0])
        if not flags and (observed != clocks or phase(stamps[:3], w[40]) != w[39]
                          or phase(prime_stamps, w[40]) != 0):
            raise ValueError(f"invalid VRD1 phase reconstruction at visit {i}")
        close = bracket(stamps[3:], edge, endpoint=0 if profile == 5 else 2)
        if demand_profile or tap_profile:
            # Unlike the opening triplet, the closing stamps are 3/3
            # clocks apart. Use the first closing stamp for the return.
            close = [bound - 6 for bound in close]
        row = dict(index=i, visit=visit, mode=MODES[mode],
                   place=DEMAND_PLACES[place] if demand_profile or tap_profile else ("near", "far")[place],
                   late=bool(late) if not demand_profile and not tap_profile else False,
                   age=age, repeat=repeat, control=control, h=h_start, v=v_start,
                   tags=[tag0, tag1], clocks=clocks, flags=flags, origin=w[40], phase=w[39],
                   beam=w[27:30], value=w[23], edge=edge, stamps=stamps, opening=opening,
                   close=close, prime=w[30:33], prime_edge=prime_edge,
                   prime_open=prime, prime_stamps=prime_stamps, prime_ri=prime_ri,
                   ri_before=ri_before, ri_after=ri_after, bank=int(bool(ri_before[1] & BANK)),
                   prime_bank=int(bool(prime_ri[1] & BANK)))
        if demand_profile:
            row.update(address=place, demand_class="clean-miss" if late else "uncached")
        if tap_profile:
            row.update(address=place, origin_offset=late, vi_origin=packet["frame"] + late,
                       demand_class="uncached")
        rows.append(row)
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
    if packet["version"] == 3:
        return tap_comparisons(packet)
    if packet["version"] == 2:
        return demand_comparisons(packet)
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


def tap_comparisons(packet):
    groups = defaultdict(lambda: ([], []))
    for row in packet["rows"]:
        if not row["flags"]:
            key = row["visit"], row["origin_offset"], row["age"]
            groups[key][row["mode"] != "H closed"].append(row)
    pairs = []
    for closed, opened in groups.values():
        choices = []
        for order_by_ri in permutations(closed):
            cohort = []
            for row, base in zip(opened, order_by_ri):
                pair = contrast(row, base)
                if pair is not None:
                    demand_match = row["ri_before"][1] == base["ri_before"][1]
                    prime_match = row["prime_ri"][1] == base["prime_ri"][1]
                    cohort.append(dict(pair, origin_offset=row["origin_offset"], vi_origin=row["vi_origin"],
                                       address=row["address"], close=row["close"], control_close=base["close"],
                                       same_demand_ri=demand_match, same_prime_ri=prime_match))
            choices.append(cohort)
        pairs.extend(max(choices, key=lambda group: (len(group), sum(
            item["same_demand_ri"] and item["same_prime_ri"] for item in group))))
    exact = [pair for pair in pairs if pair["same_demand_ri"] and pair["same_prime_ri"]]
    return {"horizontal": pairs, "matched_ri": exact}


def demand_comparisons(packet):
    rows = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"]:
            key = tuple(row[field] for field in ("visit", "age", "bank", "place", "demand_class", "mode"))
            rows[key].append(row)
    records = defaultdict(list)
    for (visit, age, bank, place, access, mode), candidates in rows.items():
        common = (visit, age, bank)
        references = {}
        if mode != "H closed":
            references["horizontal"] = (*common, place, access, "H closed")
        if access == "clean-miss":
            references["demand_class"] = (*common, place, "uncached", mode)
        if place != "same-bank":
            references["placement"] = (*common, "same-bank", access, mode)
        for name, key in references.items():
            for row in candidates:
                for control in rows.get(key, []):
                    pair = contrast(row, control)
                    if pair:
                        pair.update(demand_class=access, address=row["address"],
                                    control_address=control["address"], control_class=control["demand_class"],
                                    close=row["close"], control_close=control["close"],
                                    same_demand_ri=row["ri_before"][1] == control["ri_before"][1])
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


def horizontal_failures(packet):
    return [label for flag, label in HORIZONTAL_FAILURES.items() if packet["flags"] & flag]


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
    if packet["version"] == 3:
        by_age = defaultdict(list)
        for pair in pairs["horizontal"]:
            by_age[pair["age"]].append(pair["excess"])
        for age, clocks in sorted(by_age.items()):
            print(f"+{age:4} Count, H-open excess {min(clocks):+d} to {max(clocks):+d} CPU clocks")
    elif packet["version"] == 2:
        groups = defaultdict(Counter)
        for row in packet["rows"]:
            groups[row["place"], row["demand_class"], row["mode"]][row["clocks"]] += 1
        for (place, access, mode), hist in groups.items():
            print(place, access, mode, dict(sorted(hist.items())))
    elif packet["profile"] == 4:
        for mode in dict.fromkeys(MODES.values()):
            for place in ("near", "far"):
                for late in (False, True):
                    rows = [r for r in packet["rows"] if (r["mode"], r["place"], r["late"]) == (mode, place, late)]
                    if rows:
                        print(mode, place, "late" if late else "early", dict(Counter(r["clocks"] for r in rows)))
    else:
        packet["horizontal_failures"] = horizontal_failures(packet)
        for failure in packet["horizontal_failures"]:
            print(f"  {failure}")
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
