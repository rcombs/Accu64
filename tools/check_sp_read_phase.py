#!/usr/bin/env python3
"""Decode cached-issuer SP word returns at all six Count-derived phases."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">39I")
ROW_V1 = struct.Struct(">11I")
ROW_V2 = struct.Struct(">20I")
VISITS, PHASES = 4, 6
ARMS = (
    ("status", 0xa4040010, None, None),
    ("dma_busy", 0xa4040018, 0, 0),
    ("dmem", 0xa4000000, 0x13572468, 0x13572468),
    ("imem", 0xa4001000, 0xe6b4283d, 0xe6b4283d),
    ("pair_sham", 0xa4000100, 4, 8),
    ("pair_dmem", 0xa4000100, 4, 8),
    ("pair_imem", 0xa4001100, 4, 8),
    ("train_sham", 0xa4000100, 4, 128),
    ("train_dmem", 0xa4000100, 4, 128),
    ("train_imem", 0xa4001100, 4, 128),
)
DEVICE = ("sp full busy pc dp_status dp_end dp_current mi vi_control h_start v_start "
          "ai_len ai_status pi si refresh").split()
TIMING_FIELDS = ("elapsed_cpu", "load_count", "closing_half", "closing_residue")


def delta(a, b):
    return (a - b) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Incorrect SP phase packet size {len(raw)}")
    magic, version, ready, failed, complete, tv, prime_end, *state = HEADER.unpack_from(raw)
    if (magic, ready) != (0x53505231, 1) or version not in (1, 2):
        raise ValueError("Missing SP phase packet header")
    layout = ROW_V1 if version == 1 else ROW_V2
    if len(raw) != HEADER.size + layout.size * VISITS * PHASES * len(ARMS):
        raise ValueError(f"Incorrect SP phase packet size {len(raw)}")
    rows = []
    for values in layout.iter_unpack(raw[HEADER.size:]):
        visit, arm, requested, address, early, opening, closing, tail, first, last, selector = values[:11]
        origin = 0
        metadata = {}
        if version == 2:
            origin, age, warm, close_tail, lo, hi, ri_before, ri_after, done = values[11:]
            metadata = dict(origin=origin, age=age, warm=warm, close_tail=close_tail,
                            bank_edge=(lo, hi), ri=(ri_before, ri_after), done=done)
        before = delta(opening, early)
        open_half, close_half = 3 - before, delta(tail, closing)
        clocks = 2 * delta(closing, opening) + close_half - open_half
        rows.append(dict(visit=visit, arm=arm, requested=requested, address=address,
                         first=first, last=last, selector=selector, early=early, opening=opening,
                         closing=closing, tail=tail, opening_half=open_half, closing_half=close_half,
                         opening_residue=(2 * delta(opening, origin) + open_half) % 3,
                         closing_residue=(2 * delta(closing, origin) + close_half) % 3,
                         load_count=delta(closing, opening), elapsed_cpu=clocks, rollover=closing < opening,
                         **metadata))
    return dict(version=version, packet_sha256=sha256(raw).hexdigest(), failed=failed, complete=complete,
                tv=tv, prime_end=prime_end,
                before=dict(zip(DEVICE, state[:16], strict=True)), after=dict(zip(DEVICE, state[16:], strict=True)),
                rows=rows)


def phase(row):
    return row["arm"], row["opening_half"], row["opening_residue"]


def verify(data):
    rows = data["rows"]
    if (data["failed"], data["complete"], data["tv"]) != (0, len(rows), 1):
        return [f"Guest status {data['failed']:#x}, {data['complete']}/{len(rows)} complete"]
    issues = []
    for index, row in enumerate(rows):
        arms = PHASES * len(ARMS)
        visit, slot = divmod(index, arms)
        arm, requested = divmod(arms - 1 - slot if visit & 1 else slot, PHASES)
        name, addr, first, last = ARMS[arm]
        if (row["visit"], row["arm"], row["requested"], row["address"]) != (visit, arm, requested, addr):
            issues.append(f"Row {index}: reciprocal order or address")
        if name == "status":
            first = last = data["before"]["sp"]
        if (row["first"], row["last"]) != (first, last):
            issues.append(f"Row {index}: returned words")
        if (row["selector"] != ((requested & 1) << 8 | requested // 2)
                or row["opening_half"] not in (0, 1) or row["closing_half"] not in (0, 1)
                or not 0 < row["elapsed_cpu"] <= 4096):
            issues.append(f"Row {index}: invalid opening or closing marks")
        if data["version"] == 2:
            lo, hi = row["bank_edge"]
            ri_before, ri_after = row["ri"]
            opened = row["opening"]
            anchor = row["origin"]
            if (row["done"] != 1 or delta(opened, row["warm"]) != 4 or
                    delta(row["close_tail"], row["closing"]) != 1 + row["closing_half"] or
                    2 * (delta(opened, anchor) % 3) + row["opening_half"] != requested or
                    delta(hi, lo) > 96 or delta(opened, hi) < row["age"] or
                    delta(opened, lo) > row["age"] + 128 or ri_before != ri_after or
                    ri_before & 0x30000 != 0x30000):
                issues.append(f"Row {index}: DPC phase or RI BANK bracket")
    if len({(r["visit"], *phase(r)) for r in rows}) != len(rows):
        issues.append("Incomplete per-visit coverage of both halves and all three residues")
    return issues


def contrasts(data):
    rows = {(row["visit"], *phase(row)): row["elapsed_cpu"] for row in data["rows"]}
    result = []
    for visit in range(VISITS):
        for half in range(2):
            for residue in range(3):
                clocks = [rows[visit, arm, half, residue] for arm in range(len(ARMS))]
                result.append(dict(visit=visit, opening_half=half, opening_residue=residue,
                    imem_minus_dmem_single=clocks[3] - clocks[2],
                    pair_over_sham=[clocks[i] - clocks[4] for i in (5, 6)],
                    train_over_sham=[clocks[i] - clocks[7] for i in (8, 9)],
                    train_minus_pair_service=[clocks[i + 3] - clocks[7] - clocks[i] + clocks[4] for i in (5, 6)]))
    return result


def comparisons(data, refs):
    cohorts = defaultdict(set)
    for ref in refs:
        if ref["version"] != data["version"]:
            raise ValueError("SP phase packets use different phase references")
        if verify(ref):
            raise ValueError("Reference failed the SP phase functional or coverage checks")
        for row in ref["rows"]:
            cohorts[phase(row)].add(tuple(row[k] for k in TIMING_FIELDS))
    outcome = []
    for row in data["rows"]:
        allowed = sorted(cohorts[phase(row)])
        actual = tuple(row[k] for k in TIMING_FIELDS)
        counts = [values[0] for values in allowed]
        outcome.append(dict(visit=row["visit"], arm=ARMS[row["arm"]][0],
            opening_half=row["opening_half"], opening_residue=row["opening_residue"],
            actual=actual, allowed=allowed, signed_cpu=[actual[0] - max(counts), actual[0] - min(counts)],
            matches={key: any(v[i] == actual[i] for v in allowed) for i, key in enumerate(TIMING_FIELDS)},
            tuple_matches=actual in allowed))
    return outcome


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["issues"] = verify(data)
    misses = 0
    if not data["issues"]:
        data["contrasts"] = contrasts(data)
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            data["timing"] = comparisons(data, refs)
            misses = sum(not item["tuple_matches"] for item in data["timing"])
            print(f"{misses}/{len(data['rows'])} tuples outside matched console observations")
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    for issue in data["issues"]:
        print(issue)
    print(f"{data['complete']} rows, {len(data['issues'])} functional or coverage differences")
    return bool(data["failed"])


if __name__ == "__main__":
    raise SystemExit(main())
