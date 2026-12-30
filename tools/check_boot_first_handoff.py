#!/usr/bin/env python3
"""Decode the #1355 synthetic copy and original-epoch handoff observations."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_si_boot_phase import CLOCKS


HEAD = Struct(">4s17I")
COPY = Struct(">18I")
SHORT = Struct(">8I")
HANDOFF_BYTES = HEAD.size + 4 * COPY.size + 3 * SHORT.size
SELECTORS = (0x4d, 0x4e)
STATE = ("sp", "pi", "mi", "ri")
TUPLES = ((0x40, 0x12, 7, 3), (0x50, 0x12, 7, 3))


def delta(a, b):
    return ((b - a + 0x80000000) & 0xffffffff) - 0x80000000


def clocks(first, last):
    elapsed = 2 * delta(first, last)
    return [elapsed - 1, elapsed + 1]


def decode_handoff(data):
    if len(data) != HANDOFF_BYTES:
        raise ValueError("Truncated BFH1 record")
    magic, version, profile, flags, first, compare_saved, *pi = HEAD.unpack_from(data)
    if magic != b"BFH1" or version != 1 or profile not in SELECTORS:
        raise ValueError("Bad BFH1 header")
    stop = HEAD.size + 4 * COPY.size
    copy = []
    for row in COPY.iter_unpack(data[HEAD.size:stop]):
        keys = ("open", "first", "exit", "drain", "close", "local_end", "cart_end", "arm",
                "mismatches", "prefix_mismatches")
        copy.append(dict(zip(keys, row[:10], strict=True), before=dict(zip(STATE, row[10:14], strict=True)),
                         after=dict(zip(STATE, row[14:], strict=True))))
    short = [dict(count=t[:4], arm=t[4], compare=t[5], cause_before=t[6], cause_after=t[7])
             for t in SHORT.iter_unpack(data[stop:])]
    return dict(profile=profile, flags=flags, first=first, compare_saved=compare_saved, pi_entry=pi[:4],
                pi_before=pi[4:8], pi_after=pi[8:], copy=copy, short=short)


def score_copy(r):
    failed = 0
    if (r["mismatches"] or r["prefix_mismatches"] or r["local_end"] != 0xa4000fc0
            or r["cart_end"] != 0xb0000fc0):
        failed |= 2
    if (delta(r["open"], r["exit"]) <= 0 or delta(r["exit"], r["drain"]) < 0
            or delta(r["drain"], r["close"]) < 0
            or (r["first"] != 0 if r["arm"] & 1 else
                delta(r["open"], r["first"]) < 0 or delta(r["first"], r["exit"]) < 0)):
        failed |= 4
    before, after = r["before"], r["after"]
    if (before["sp"] & 13 != 1 or before["sp"] != after["sp"] or (before["pi"] | after["pi"]) & 7
            or (before["mi"] ^ after["mi"]) & 0x37):
        failed |= 8
    return failed


def score_short(r, compare):
    a, b, c, d = r["count"]
    if (r["compare"] != compare or (r["cause_before"] | r["cause_after"]) & 0x8000
            or delta(b, c) < 0 or delta(c, d) < 0 or (b != 0 or not d if r["arm"] == 0 else delta(a, b) <= 0)):
        return 16
    return 0


def expected_compare(p, row):
    saved = p["compare_saved"]
    if row["arm"] != 1:
        return saved
    return 0x80000000 if saved == 0x40000000 else 0x40000000


def verify(p):
    reverse = p["profile"] == SELECTORS[1]
    finished = (range(3, -1, -1), range(2, -1, -1)) if reverse else (range(4), range(3))
    for key, order in zip(("copy", "short"), finished, strict=True):
        if [r["arm"] for r in p[key]] != list(order):
            raise ValueError(f"Missing or misordered {key} visits")
    if p["flags"] or any(map(score_copy, p["copy"])) or any(score_short(r, expected_compare(p, r)) for r in p["short"]):
        raise ValueError("BFH1 guest guards failed")
    if tuple(p["pi_entry"]) not in TUPLES or not p["pi_entry"] == p["pi_before"] == p["pi_after"]:
        raise ValueError("Unexpected PI Domain 1 timing")


def slots(stamps, residues):
    return sorted({divmod(stamp - residue, CLOCKS) for stamp, residue in product(stamps, residues)})


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def analyze(path):
    from analyze_boot_joint_phase import compare
    from analyze_boot_serial_lat import bank_epochs
    from check_boot_preclear import analyze as analyze_bank

    packet = analyze_bank(path.read_bytes())
    boot = compare(path, packet)
    stamps, residues = boot["first_cpu_clocks"], boot["serial_old_cpu_residues"]
    boot.update(copy_exit_slots_and_ages=slots(stamps, residues), bank_epochs=bank_epochs(packet))
    if p := packet.get("first_handoff"):
        verify(p)
        if p["first"] != boot["first_count"]:
            raise ValueError("BFH1 changed the recorded 0x1040 tap")
        visits = sorted(p["copy"], key=lambda r: r["arm"])
        for r in visits:
            r.update(wrapped_to_exit=clocks(r["open"], r["exit"]), exit_to_drain=clocks(r["exit"], r["drain"]),
                     drain_to_return=clocks(r["drain"], r["close"]))
            if not r["arm"] & 1:
                r.update(entry_to_exit=clocks(r["first"], r["exit"]), wrapper_to_entry=clocks(r["open"], r["first"]))
        p["tap_minus_sham_cpu_clocks"] = [subtract(visits[i]["wrapped_to_exit"], visits[i + 1]["wrapped_to_exit"])
                                         for i in (0, 2)]
        p["sync_minus_nop_cpu_clocks"] = [subtract(visits[i]["exit_to_drain"], visits[i + 2]["exit_to_drain"])
                                         for i in (0, 1)]
        for r in p["short"]:
            a, b, c, d = r["count"]
            r["first_to_return_cpu_clocks"] = clocks(a, b) if r["arm"] else None
            r["return_spacing_cpu_clocks"] = [clocks(b, c), clocks(c, d)]
        # The two controls retain the old epoch. The old-epoch slot is
        # bounded by the first tap and immediately following return.
        controls = [r["first_to_return_cpu_clocks"][1] for r in p["short"] if r["arm"]]
        p["short_write_slot_from_first_cpu_clocks_control_bound"] = [0, max(controls)]
        boot["handoff_replay"] = p
    return boot


def condition(boots):
    envelopes = {}
    for boot in boots:
        if p := boot.get("handoff_replay"):
            lat = p["pi_entry"][0]
            visits = sorted(p["copy"], key=lambda r: r["arm"])
            # Refer the equal-size shams to the same DMEM entry using the
            # observed wrapper-to-entry span. Include both tap variants
            # and every observed boot for the matching PI tuple.
            for i in (0, 2):
                envelopes.setdefault(lat, []).append(visits[i]["entry_to_exit"])
                envelopes[lat].append(subtract(visits[i + 1]["wrapped_to_exit"], visits[i]["wrapper_to_entry"]))
    for boot in boots:
        if p := boot.get("handoff_replay"):
            windows = envelopes[p["pi_entry"][0]]
            copy = [min(w[0] for w in windows), max(w[1] for w in windows)]
            start = subtract(boot["first_cpu_clocks"], copy)
            # The replay tap precedes the first setup instruction by one
            # uncached DMEM fetch. Project the next slot separately using
            # the short leaf's adjacent reads with an unchanged epoch.
            fetches = [bounds for row in p["short"] if row["arm"] for bounds in row["return_spacing_cpu_clocks"]]
            fetch = [min(w[0] for w in fetches), max(w[1] for w in fetches)]
            prelude = [start[0] + fetch[0], start[1] + fetch[1]]
            residues = boot["serial_old_cpu_residues"]
            p.update(measured_copy_cpu_clocks=copy, inferred_entry_cpu_clocks=start,
                     inferred_entry_slots_and_ages=slots(range(start[0], start[1] + 1), residues),
                     observed_dmem_fetch_cpu_clocks=fetch, projected_first_prelude_cpu_clocks=prelude,
                     projected_first_prelude_slots_and_ages=slots(range(prelude[0], prelude[1] + 1), residues))
    return boots


def reciprocal_contrasts(boots):
    groups = {}
    for boot in boots:
        if p := boot.get("handoff_replay"):
            groups.setdefault(p["profile"], {}).setdefault(p["pi_entry"][0], []).append(boot)
    contrasts = []
    for profile, arms in groups.items():
        for base, lat in product(arms.get(0x40, []), arms.get(0x50, [])):
            b, t = base["handoff_replay"], lat["handoff_replay"]
            contrasts.append(dict(profile=profile, base=base["path"], lat=lat["path"],
                                  copy_exit_cpu_clocks=subtract(lat["first_cpu_clocks"], base["first_cpu_clocks"]),
                                  replay_cpu_clocks=subtract(t["measured_copy_cpu_clocks"], b["measured_copy_cpu_clocks"]),
                                  inferred_entry_cpu_clocks=subtract(t["inferred_entry_cpu_clocks"],
                                                                     b["inferred_entry_cpu_clocks"])))
    return contrasts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    args = parser.parse_args()
    try:
        boots = condition([analyze(path) for path in args.packets])
        print(json.dumps(dict(boots=boots, lat_minus_base=reciprocal_contrasts(boots)), indent=2, default=str))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
