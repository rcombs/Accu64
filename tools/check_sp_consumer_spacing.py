#!/usr/bin/env python3
"""Decode SPU1 and compare SP store, consumer placement and back-edge timing."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_imem_store_stream import HEADER, ROW, BANKS
from scope_mailbox import decode as decode_mailbox

PROFILES = (10, 11)
SHAPES = ("single", "target-loop", "lead-loop")
FOLLOWERS = ("register", "same", "other")
PLAN = tuple(product(SHAPES, BANKS, BANKS, FOLLOWERS, (0, 1), (False, True)))
SEED, GUARD = 0xE5A43CE5, 0x647E2A51
INITIAL = (
    (0x91c3a5fe, 0x957a604d, 0xc7296ad4, 0x84391f72, 0x3ea51f26),
    (0x632dd6ab, 0x6b49fa83, 0xb87ce540, 0x4f025cb9, 0xc4b67e31),
)


def schedule(profile):
    cells = [6 * case + phase for case, (_, issuer, _, follower, _, _) in enumerate(PLAN)
             for phase in range(6) if profile or (issuer == "imem" and follower != "other" and phase % 3 == 0)]
    return cells[::-1] if profile == PROFILES[1] else cells


def measure(rows):
    cohorts = defaultdict(dict)
    for row in rows:
        if row["phase_ok"]:
            key = tuple(row[field] for field in ("shape", "issuer", "bank", "phase"))
            cohorts[key][row["follower"], row["delay"], row["offer"]] = row
    comparisons = []
    for key, visits in cohorts.items():
        followers = {follower for follower, _, _ in visits}
        if len(visits) != len(followers) * 4 or "register" not in followers:
            continue
        store = {(f, d): visits[f, d, True]["clocks"] - visits[f, d, False]["clocks"]
                 for f in followers for d in range(2)}
        low = max(r["age"][0] for r in visits.values())
        high = min(r["age"][1] for r in visits.values())
        results = {}
        for f in sorted(followers):
            results[f] = dict(
                control=[visits[f, d, False]["clocks"] for d in range(2)],
                offered=[visits[f, d, True]["clocks"] for d in range(2)],
                store_excess=[store[f, d] for d in range(2)],
                load_store_interaction=[store[f, d] - store["register", d] for d in range(2)],
                consumer_on_store_excess=store[f, 1] - store[f, 0],
            )
        comparisons.append(dict(plan=key, bank_age=[low, high] if low <= high else None, followers=results))
    return comparisons


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4008, "SPU1"):
            raise ValueError("Expected a #4008 SPU1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SPU1 header")
    magic, version, profile, count, flags, origin, elapsed, runner, *state = HEADER.unpack_from(data)
    plan = schedule(profile)
    if (magic != b"SPU1" or version not in (1, 2) or profile not in (0, *PROFILES)
            or count > len(plan) or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect SPU1 layout or selector")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        stamps, edge = w[:6], w[6:8]
        value, cell = w[8:10]
        if cell != plan[index]:
            raise ValueError(f"Unexpected SPU1 cell at row {index}")
        which, phase = divmod(cell, 6)
        shape, issuer, bank, follower, delay, offer = PLAN[which]
        read_bank = None if follower == "register" else bank if follower == "same" else BANKS[1 - BANKS.index(bank)]
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        observed = 2 * (((stamps[2] - origin) & MASK) % 3) + half
        age = ((stamps[2] - edge[1]) & MASK, (stamps[2] - edge[0]) & MASK)
        clocks, errors, contrast, expected = w[24:]
        ok = (observed == phase and exact_cycles(stamps) == clocks and clocks <= 5000
              and 64 <= age[0] <= 128 and ((edge[1] - edge[0]) & MASK) <= 128)
        rows.append(dict(cell=cell, phase=phase, realized=observed, phase_ok=ok, stamps=stamps, edge=edge, age=age,
                         clocks=clocks, flags=errors, value=value, words=w[10:20], guards=w[20:24],
                         guest_contrast=contrast, expected_clocks=expected, shape=shape, issuer=issuer,
                         bank=bank, follower=follower, read_bank=read_bank, delay=delay, offer=offer))
    return dict(version=version, profile=profile, count=count, expected=len(plan), flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, before=state[:7], after=state[7:], mailbox=mailbox,
                rows=rows, comparisons=measure(rows))


def check(packet):
    if (packet["count"] != packet["expected"] or packet["flags"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"SPU1 scope failed with flags {packet['flags']:#x}")
    if any(c["bank_age"] is None for c in packet["comparisons"]):
        raise ValueError("SPU1 setup apertures do not overlap")
    cells = {r["cell"]: r for r in packet["rows"]}
    for r in packet["rows"]:
        words = [list(bank) for bank in INITIAL]
        if r["offer"]:
            words[BANKS.index(r["bank"])][0] = SEED
        operand = SEED if r["read_bank"] is None else words[BANKS.index(r["read_bank"])][0]
        value = SEED
        for _ in range(1 if r["shape"] == "single" else 8):
            value = ((value << 1) ^ (operand ^ SEED)) & MASK
        if (r["flags"] or not r["phase_ok"] or r["value"] != value
                or list(r["words"]) != words[0] + words[1] or r["guards"] != (GUARD,) * 4):
            raise ValueError(f"SPU1 cell {r['cell']} failed")
        baseline = cells[r["cell"] - 6] if r["offer"] else r
        if packet["version"] >= 2 and (r["clocks"] != r["expected_clocks"]
                                      or r["guest_contrast"] != r["clocks"] - baseline["clocks"]):
            raise ValueError(f"SPU1 cell {r['cell']} timing failed")


def outcomes(packet):
    return {r["cell"]: (r["clocks"], r["value"], r["words"], r["guards"]) for r in packet["rows"]}


def back_edge_effects(packet):
    lookup = {tuple(r["plan"]): r["followers"] for r in packet["comparisons"]}
    for (shape, *key), target in lookup.items():
        lead = lookup.get(("lead-loop", *key))
        if shape == "target-loop" and lead:
            yield dict(plan=key, target_minus_lead_store={
                f: [a - b for a, b in zip(target[f]["store_excess"], lead[f]["store_excess"])]
                for f in target
            }, target_minus_lead_interaction={
                f: [a - b for a, b in zip(target[f]["load_store_interaction"], lead[f]["load_store_interaction"])]
                for f in target
            })


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        reports = [decode(p.read_bytes()) for p in args.packets]
        for report in reports:
            report["back_edges"] = list(back_edge_effects(report))
        print(json.dumps(reports, indent=2))
        if args.check:
            for report in reports:
                check(report)
        if args.reciprocal and (len(reports) != 2 or {r["profile"] for r in reports} != set(PROFILES)
                                or outcomes(reports[0]) != outcomes(reports[1])):
            raise ValueError("Reciprocal SPU1 outcomes differ")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
