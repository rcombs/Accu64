#!/usr/bin/env python3
"""Check #4008 SRTD packets and compare the phase-matched store effects."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_pi_read_admission import passing_result
from check_sp_consumer_spacing import GUARD, INITIAL
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_store_phase import RI_BANK, RI_ENABLE
from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s150I")
ROW = struct.Struct(">22I3i")
PROFILES = (0x10, 0x11)
ROUTES = ("line", "next", "untaken", "far")
FOLLOWERS = ("alu", "same", "other", "same-spaced", "other-spaced")
SINGLE = tuple(product((0, 1), FOLLOWERS))
TRAIN = ((0, "alu"), (0, "same"), (1, "other-spaced"))
PLAN = tuple((groups, route, position, bank, gap, follower, offer, phase)
             for groups, followers in ((1, SINGLE), (3, TRAIN))
             for route, position, bank in product(ROUTES, ("pre", "delay"), (0, 1))
             for gap, follower in followers
             for offer, phase in product((False, True), range(6)))
STORE = 0xE5A43CE5
EXTRA_SLOT = {
    0: (("same", "other", "same-spaced", "other-spaced"), ("same", "other")),
    1: (("same", "other"), ()),
}


def reference(cell):
    groups, _, position, bank, gap, follower, offer, phase = cell
    store = (3, 9)[bank] if offer else 0
    if offer and position == "delay" and follower in EXTRA_SLOT[bank][gap]:
        store += 3
    total = (785 if groups == 1 else 1745) - phase % 3 + groups * (27 * (follower != "alu") + store)
    return total, groups * store


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "SRTD"):
            raise ValueError("Expected a #4008 SRTD mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SRTD header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    if (magic != b"SRTD" or version not in (1, 2) or profile not in PROFILES or count > len(PLAN)
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid SRTD layout or selector")
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = raw[:6], raw[6:8]
        value, lo, hi, ri, end, cell = raw[8:14]
        if cell != (i if profile == PROFILES[0] else len(PLAN) - 1 - i):
            raise ValueError(f"Unexpected SRTD cell {cell} at row {i}")
        groups, route, position, bank, gap, follower, offer, phase = PLAN[cell]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - origin) & MASK) % 3) + opening_half
        bank_age = (stamps[2] - edge[1]) & MASK
        end_age = (end - edge[0]) & MASK
        clocks, errors, expected, contrast, interaction = raw[20:]
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and clocks <= 5000
                    and 64 <= bank_age <= 128 and ((edge[1] - edge[0]) & MASK) <= 128
                    and ((end - stamps[5]) & MASK) < 2048 and end_age < 2048
                    and ri & RI_BANK and not ((ri ^ state[6]) & ~RI_BANK))
        words = tuple(STORE if offer and b == bank else INITIAL[b][0] for b in (0, 1))
        operand = STORE if follower == "alu" else words[bank ^ follower.startswith("other")]
        tag = 0x54E8 if route == "far" else 0xCA31
        witness = 0
        for _ in range(groups):
            witness = ((witness << 1) & MASK) ^ (operand ^ STORE) ^ tag
        data_ok = raw[14:16] == words and raw[16:20] == (GUARD,) * 4 and value == witness and lo == hi == 0
        rows.append(dict(cell=cell, groups=groups, route=route, position=position, bank=bank, gap=gap,
                         follower=follower, offer=offer, phase=phase, realized=realized,
                         opening_half=opening_half, closing_half=closing_half, stamps=stamps, edge=edge,
                         bank_age=bank_age, post_bank_age=end_age, post_count=end, ri=ri,
                         value=value, words=raw[14:16], guards=raw[16:20], phase_ok=bool(phase_ok),
                         data_ok=data_ok, clocks=clocks, flags=errors, expected=expected,
                         contrast=contrast, interaction=interaction))
    return dict(version=version, profile=profile, count=count, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, before=state[:7], after=state[7:14], horizontal=tuple(state[14:16]),
                restored=state[16], mailbox=mailbox, rows=rows)


def timings(packet):
    return {PLAN[r["cell"]]: r["clocks"] for r in packet["rows"] if r["phase_ok"] and r["data_ok"]}


def issues(packet):
    if (packet["flags"] or packet["count"] != len(PLAN) or packet["restored"] != 1
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        yield f"Guest flags {packet['flags']:#x}, {packet['count']} visits, restore {packet['restored']}"
    before, after = packet["before"], packet["after"]
    for state in (before, after):
        if state[0] & 0xD != 1 or any(state[2:5]) or state[5] & 3 or not state[6] & RI_ENABLE:
            yield f"SP, VI or refresh was active: {state}"
    if before[:2] != after[:2] or (before[6] ^ after[6]) & ~RI_BANK or packet["horizontal"] != (3093, 0x0C150C15):
        yield "SP, VI geometry or RI changed"
    clocks = timings(packet)
    for r in packet["rows"]:
        label = f"Cell {r['cell']}"
        if r["flags"] or not r["phase_ok"] or not r["data_ok"]:
            yield f"{label}: flags {r['flags']:#x}, phase valid {r['phase_ok']}, data valid {r['data_ok']}"
            continue
        total, store = reference(PLAN[r["cell"]])
        if packet["version"] == 2 and (r["clocks"], r["expected"]) != (total, total):
            yield f"{label}: {r['clocks']} clocks, guest expected {r['expected']}, reference {total}"
        groups, _, position, bank, gap, follower, offer, phase = PLAN[r["cell"]]
        sham = (*PLAN[r["cell"]][:-2], False, phase)
        line = (groups, "line", position, bank, gap, follower, offer, phase)
        line_sham = (*line[:-2], False, phase)
        if all(key in clocks for key in (sham, line, line_sham)):
            contrast = r["clocks"] - clocks[sham]
            interaction = contrast - (clocks[line] - clocks[line_sham])
            if (contrast, interaction) != (r["contrast"], r["interaction"]):
                yield f"{label}: contrasts {(contrast, interaction)}, guest {(r['contrast'], r['interaction'])}"
            if packet["version"] == 2 and (contrast, interaction) != (store, 0):
                yield f"{label}: contrasts {(contrast, interaction)}, reference {(store, 0)}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reports = [decode(path.read_bytes()) for path in args.packet]
    failures = []
    for path, packet in zip(args.packet, reports, strict=True):
        if not args.json:
            print(f"{path.name}: {packet['count']} visits, profile {packet['profile']:#x}, flags {packet['flags']:#x}")
        failures.extend(f"{path}: {issue}" for issue in issues(packet))
    if len(reports) > 1 and args.check:
        first = timings(reports[0])
        for path, packet in zip(args.packet[1:], reports[1:], strict=True):
            other = timings(packet)
            different = sum(first.get(k) != other.get(k) for k in first.keys() | other.keys())
            if different:
                failures.append(f"{path}: {different} different phase-matched absolute times")
    if args.json:
        print(json.dumps(reports, indent=2))
    if args.check and failures:
        parser.exit(1, "\n".join(failures[:20]) + f"\n{len(failures)} check failures\n")


if __name__ == "__main__":
    main()
