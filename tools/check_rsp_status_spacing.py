#!/usr/bin/env python3
"""Decode #1516 RSB1 SP_STATUS store-to-read brackets and signed quartets."""
import argparse
from itertools import product
import json
from pathlib import Path
import struct

TREATMENTS = ("set-from-clear", "set-already-set", "clear-from-set", "noop-clear", "noop-set")
ROUTES = ("direct", "detour-0", "detour-1", "detour-2", "detour-4", "detour-8", "detour-16", "detour-32")
NOPS = (0, 0, 1, 2, 4, 8, 16, 32)
HEADER = ("magic version count flags stride code body release offer load return_cut sled sled_return "
          "imem dmem base_status old_mask worker_hash").split()
FIELDS = ("visit running sync route nops treatment write bus flags beam_lo beam_hi release_lo release_hi beam "
          "status offer_open load_open return_close use_close fixed_close tail_close loaded consumed verified "
          "initial_seed load_seed command staged_sp control h_start v_start width compare beam_after ri_before "
          "ri_after mi_after sp_after marker pc ack").split()
KEY = ("visit", "running", "sync", "route", "treatment", "write", "bus")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def ticks(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def brackets(row):
    return {
        "store_to_read": ticks(row["load_open"], row["offer_open"]),
        "return": ticks(row["return_close"], row["load_open"]),
        "use": ticks(row["use_close"], row["return_close"]),
        "load_age": ticks(row["load_open"], row["beam_hi"]),
        "offer_age": ticks(row["offer_open"], row["beam_hi"]),
    }


def quartet(key, members):
    spans = [brackets(row) for row in members]
    both_sham, read_only, write_only, both = spans
    intersections = {}
    for edge in ("release_lo", "offer_open", "load_open"):
        intersections[edge] = [
            max(ticks(row[edge], row["beam_hi"]) for row in members),
            min(ticks(row[edge], row["beam_lo"]) for row in members),
        ]
    paired = len({row["beam"] for row in members}) == 1 and all(
        lo <= hi for lo, hi in intersections.values())
    after_store = both["return"] - write_only["return"]
    isolated = read_only["return"] - both_sham["return"]
    return {
        "key": key,
        "phase_overlap": paired,
        "aperture_intersections": intersections,
        "equal_store_to_read": len({row["store_to_read"] for row in spans}) == 1,
        "equal_load_age": len({row["load_age"] for row in spans}) == 1,
        "ri_equal": len({(row["ri_before"], row["ri_after"]) for row in members}) == 1,
        "spans": spans,
        "load_after_store_minus_sham": after_store,
        "isolated_load_minus_sham": isolated,
        "raw_readback_minus_isolated": both["return"] - read_only["return"],
        "sham_adjusted": after_store - isolated,
    }


def decode(raw):
    header = struct.Struct(f">{len(HEADER)}I")
    row_struct = struct.Struct(f">{len(FIELDS)}I")
    result = dict(zip(HEADER, header.unpack_from(raw)))
    require((result["magic"], result["version"], result["stride"]) == (0x52534231, 1, row_struct.size),
            "Unexpected RSB1 header")
    require(len(raw) == header.size + result["count"] * row_struct.size, "RSB1 payload length")
    result["rows"] = [dict(zip(FIELDS, words)) for words in row_struct.iter_unpack(raw[header.size:])]
    table = {}
    for row in result["rows"]:
        key = tuple(row[name] for name in KEY)
        require(key not in table, f"Duplicate RSB1 visit {key}")
        table[key] = row
    comparisons = []
    for key, row in table.items():
        if key[-2:] != (1, 1) or row["flags"]:
            continue
        members = [table.get((*key[:-2], w, b)) for w, b in product(range(2), repeat=2)]
        if all(member and not member["flags"] for member in members):
            comparisons.append(quartet(key[:-2], members))
    result["comparisons"] = comparisons
    return result


def check(result):
    require(not result["flags"], f"Guest flags {result['flags']:#x}")
    sequence = [
        (*state, *arm)
        for state in ((0, 1), (0, 0), (1, 1), (1, 0))
        for arm in product(range(8 if state == (0, 1) else 6), range(len(TREATMENTS)), range(2), range(2))
    ]
    expected = [(0, *key) for key in sequence] + [(1, *key) for key in reversed(sequence)]
    actual = [tuple(row[k] for k in KEY) for row in result["rows"]]
    require(actual == expected, "Missing or out-of-order RSB1 visits")
    require(result["code"] == 0x801A8000 and not result["body"] & 31, "CPU scratch alignment")
    require([result[k] - result["body"] for k in ("offer", "load", "return_cut")] == [8, 20, 24],
            "Unexpected fixed access PCs")
    require(result["sled_return"] - result["sled"] == 128, "Unexpected spacing sled length")
    for number, row in enumerate(result["rows"]):
        require(not row["flags"] and all(value >= 0 for value in brackets(row).values()),
                f"Invalid RSB1 observation in row {number}")
        require(row["status"] == result["base_status"] and row["nops"] == NOPS[row["route"]],
                f"Wrong CP0 context or spacing in row {number}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    print(json.dumps(report, indent=2))
    if args.check:
        check(report)


if __name__ == "__main__":
    main()
