#!/usr/bin/env python3
"""Decode #2497 RCD1 BANK sweeps and quiet branch dependencies."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_ri_collision import BANK, difference, overlap
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s18I")
VISIT = Struct(">45IiIIiiII")
BRANCH_VISIT = Struct(">45IiIIiiIIII")
MODES = ("uncached-word", "clean-refill", "hot-hit")
PORTS = (0xA01B2A00, 0x801B2A00, 0x801B2A00)
PRIMES = {4: 0xA01B2B00, 5: 0xA01B3300, 6: 0xA01B2B00, 7: 0xA01B3300}


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "RCD1"):
            raise ValueError("Expected the #2497 RCD1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RCD1 header")
    (magic, version, profile, expected, count, errors, duration, ri, ri_after, select,
     code, load_pc, origin, control, h_start, v_start, h_sync, v_sync, leap) = HEADER.unpack_from(raw)
    branches = profile in (6, 7)
    stride = BRANCH_VISIT if branches else VISIT
    phases = range(6) if branches else (0, 3)
    if (magic, version) != (b"RCD1", 2 if branches else 1) or profile not in PRIMES or count > expected or (
            len(raw) != HEADER.size + count * stride.size):
        raise ValueError("Unexpected RCD1 layout or visit count")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("RCD1 packet profile differs from mailbox selection")
    rows = []
    for i, words in enumerate(stride.iter_unpack(raw[HEADER.size:])):
        samples = [list(words[j:j + 3]) for j in range(0, 27, 3)]
        stamp = list(words[27:33])
        prime = list(words[33:36])
        (value, tag_before, tag_after, edge, stage, anchor, target_phase, port, first_bank,
         offset, kind, prime_port, edge_lo, edge_hi, clocks, flags) = words[36:52]
        if kind >= len(MODES) or first_bank not in (0, BANK) or port != PORTS[kind] or (
                prime_port != PRIMES[profile] or anchor != origin or target_phase not in phases):
            raise ValueError(f"Invalid RCD1 arm at row {i}")
        half = difference(stamp[1], stamp[0]) - 1
        phase = (2 * (((stamp[2] - anchor) & 0xffffffff) % 3) + half) if stage and half in (0, 1) else None
        # The final opening stamp is one CPU instruction before the LW.
        issue = 2 * difference(stamp[2], edge) + half + 1
        opening = None
        if stage and not flags and edge_lo <= edge_hi:
            opening = [issue - 2 * edge_hi - 1, issue - 2 * edge_lo]
        closing = [bound + clocks for bound in opening] if opening is not None else None
        first_ri, second_ri = samples[7:9]
        rows.append(dict(index=i, offset=offset, nominal_issue=issue, kind=MODES[kind], phase=phase, goal=target_phase,
                         issue_phase=None if phase is None else (phase + 1) % 6,
                         bank=first_bank >> 16, port=port, prime_port=prime_port, clocks=clocks,
                         value=value, tags=[tag_before, tag_after], errors=flags, stage=stage,
                         edge=[edge_lo, edge_hi], predicted_count=edge, opening=opening, closing=closing,
                         stamps=stamp, prime=prime, origin=anchor, pre=samples[:4], post=samples[4:7],
                         confirm=[first_ri, second_ri],
                         bank_changed=[bool((event[1] ^ samples[3][1]) & BANK)
                                       for event in (first_ri, second_ri)]))
        if branches:
            slot_value, variant = words[52:]
            if variant > 7 or offset != -144:
                raise ValueError(f"Invalid RCD1 branch selection at row {i}")
            rows[-1].update(visit=int(i >= expected // 2), slot_value=slot_value, variant=variant,
                            branch="BEQ" if variant & 4 else "BNE",
                            branch_loaded=bool(variant & 1), slot_loaded=bool(variant & 2))
    return dict(version=version, profile=profile, expected=expected, count=count, errors=errors, duration=duration,
                ri=ri, ri_after=ri_after, select=select, code=code, load_pc=load_pc, origin=origin,
                video=[control, h_start, v_start, h_sync, v_sync, leap], mailbox=mailbox, rows=rows)


def contrasts(rows):
    valid = [row for row in rows if not row["errors"] and row["stage"] and row["opening"] is not None]
    quiet = {(r["kind"], r["phase"], r["bank"], r["offset"] > 0): r for r in valid if abs(r["offset"]) == 144}
    groups = defaultdict(list)
    for row in valid:
        side = row["opening"][0] >= 0
        controls = [quiet.get((row["kind"], row["phase"], row["bank"], side))]
        if row["opening"][0] < 0 <= row["opening"][1]:
            controls.append(quiet.get((row["kind"], row["phase"], row["bank"], True)))
        if all(controls):
            excess = [row["clocks"] - q["clocks"] for q in controls]
            row["excess"] = [min(excess), max(excess)]
            row["baseline"] = [q["index"] for q in controls]
            groups[row["phase"], row["bank"], row["kind"], row["offset"]].append(row)
    matched = []
    for word in valid:
        if word["kind"] != MODES[0] or "excess" not in word:
            continue
        for refill in groups[word["phase"], word["bank"], MODES[1], word["offset"]]:
            if word["bank_changed"] != refill["bank_changed"] or not overlap(word["opening"], refill["opening"]):
                continue
            opening = [max(word["opening"][0], refill["opening"][0]), min(word["opening"][1], refill["opening"][1])]
            a, b = word["excess"], refill["excess"]
            matched.append(dict(word=word["index"], refill=refill["index"], opening=opening,
                                phase=word["phase"], bank=word["bank"],
                                nominal_stagger=refill["nominal_issue"] - word["nominal_issue"],
                                refill_minus_word=[b[0] - a[1], b[1] - a[0]]))
    return matched


def branch_contrasts(rows):
    groups = defaultdict(dict)
    for row in rows:
        if row["errors"] or not row["stage"] or row["opening"] is None:
            continue
        key = row["visit"], row["kind"], row["phase"], row["bank"], row["branch"]
        groups[key][row["variant"] & 3] = row
    matched = []
    for (visit, kind, phase, bank, branch), group in groups.items():
        if len(group) != 4:
            continue
        arms = [group[i] for i in range(4)]
        independent, branch_load, slot_load, both_load = [row["clocks"] for row in arms]
        matched.append(dict(visit=visit, kind=kind, phase=phase, bank=bank, branch=branch,
                            rows=[r["index"] for r in arms], clocks=[r["clocks"] for r in arms],
                            branch_alone=branch_load - independent, branch_with_slot=both_load - slot_load,
                            slot_alone=slot_load - independent, slot_with_branch=both_load - branch_load))
    return matched


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")
    rows = packet["rows"]
    branches = packet["version"] == 2
    matched = branch_contrasts(rows) if branches else contrasts(rows)
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, matched=matched), indent=2) + "\n")
    print(f"RCD1 parameter {packet['profile']} {packet['count']}/{packet['expected']} visits, flags {packet['errors']:#x}")
    if failed := Counter(row["errors"] for row in rows if row["errors"]):
        print("Visit error masks", dict(failed))
    if branches:
        for mode in MODES:
            tuples = sorted({tuple(group["clocks"]) for group in matched if group["kind"] == mode})
            print(f"{mode}: independent / branch / slot / both clocks {tuples}")
        print(f"{len(matched)} complete branch and slot quartets")
    else:
        for mode in MODES:
            selected = [r for r in rows if r["kind"] == mode and "excess" in r]
            if selected:
                print(f"{mode}: clocks {min(r['clocks'] for r in selected)}–{max(r['clocks'] for r in selected)}, "
                      f"excess {min(r['excess'][0] for r in selected):+}…{max(r['excess'][1] for r in selected):+}")
        if matched:
            print(f"{len(matched)} BANK- and phase-matched word/refill pairs with overlapping openings")
    meta = packet["mailbox"]
    bounds_pass = not meta or (meta["result"][0] == 8 and meta["result"][2] <= meta["result"][1] <= meta["result"][3]) or (
        meta["result"][0] == 1 and meta["result"][1] == meta["result"][2])
    incomplete = len(matched) * 4 != packet["expected"] if branches else not matched
    return int(args.check and (bool(packet["errors"]) or packet["count"] != packet["expected"] or incomplete or not bounds_pass))


if __name__ == "__main__":
    raise SystemExit(main())
