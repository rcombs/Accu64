#!/usr/bin/env python3
"""Decode #1516 RSD1 and compare SP_STATUS return and use apertures."""
import argparse
from itertools import product
import json
from pathlib import Path
import struct

SHAPES = ("adjacent-dependent", "adjacent-independent", "independent-gap", "count-before-use")
HEADER = ("magic version count flags stride code body release offer load use fixed_close "
          "imem dmem base_status old_mask worker_hash").split()
FIELDS = ("visit width exl running readback bus shape flags beam_lo beam_hi release_lo release_hi "
          "beam status offer_open load_open pre_use sample_close fixed_close tail_close loaded consumed "
          "verified independent_seed load_seed reserved control h_start v_start width_echo compare "
          "ri_before ri_after beam_after mi_after sp_after marker pc ack").split()
KEY = ("visit", "width", "exl", "running", "readback", "bus", "shape")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def ticks(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def spans(row):
    result = {
        "offer": ticks(row["load_open"], row["offer_open"]),
        "sample": ticks(row["sample_close"], row["load_open"]),
        "fixed": ticks(row["fixed_close"], row["load_open"]),
    }
    if row["shape"] == SHAPES.index("count-before-use"):
        result["return_cut"] = ticks(row["pre_use"], row["load_open"])
        result["after_return_cut"] = ticks(row["sample_close"], row["pre_use"])
    return result


def matching(rows):
    overlap = {}
    for edge in ("release_lo", "load_open"):
        overlap[edge] = [
            max(ticks(row[edge], row["beam_hi"]) for row in rows),
            min(ticks(row[edge], row["beam_lo"]) for row in rows),
        ]
    return {
        "phase_overlap": len({row["beam"] for row in rows}) == 1 and
                         all(lo <= hi for lo, hi in overlap.values()),
        "aperture_intersections": overlap,
        "ri_equal": len({(row["ri_before"], row["ri_after"]) for row in rows}) == 1,
    }


def differences(a, b):
    x, y = spans(a), spans(b)
    return {k: v - y[k] for k, v in x.items() if k in y}


def decode(raw):
    header = struct.Struct(f">{len(HEADER)}I")
    row_struct = struct.Struct(f">{len(FIELDS)}I")
    result = dict(zip(HEADER, header.unpack_from(raw)))
    require((result["magic"], result["version"], result["stride"]) == (0x52534431, 1, row_struct.size),
            "Unexpected RSD1 header")
    require(len(raw) == header.size + result["count"] * row_struct.size, "RSD1 payload length")
    result["rows"] = [dict(zip(FIELDS, values)) for values in row_struct.iter_unpack(raw[header.size:])]
    table = {}
    for row in result["rows"]:
        key = tuple(row[name] for name in KEY)
        require(key not in table, f"Duplicate RSD1 visit {key}")
        table[key] = row
    comparisons = []
    for key, row in table.items():
        if not row["bus"] or row["flags"]:
            continue
        visit, width, exl, running, readback, bus, shape = key
        sham = table.get((*key[:5], 0, shape))
        if sham is None or sham["flags"]:
            continue
        signed = differences(row, sham)
        comparisons.append({"kind": "load-minus-sham", "key": key,
                            **matching((row, sham)), "signed": signed})
        peers = []
        if shape:
            peers.append(("shape-minus-adjacent-dependent", (*key[:-1], 0)))
        if readback:
            peers.append(("readback-minus-isolated", (visit, width, exl, running, 0, bus, shape)))
        if exl:
            peers.append(("exl-minus-ie-masked", (visit, width, 0, running, readback, bus, shape)))
        if running:
            peers.append(("running-minus-parked", (visit, width, exl, 0, readback, bus, shape)))
        if width:
            peers.append(("width-320-minus-zero", (visit, 0, exl, running, readback, bus, shape)))
        for kind, peer_key in peers:
            peer = table.get(peer_key)
            peer_sham = table.get((*peer_key[:5], 0, peer_key[-1]))
            if peer is None or peer_sham is None or peer["flags"] or peer_sham["flags"]:
                continue
            baseline = differences(peer, peer_sham)
            comparisons.append({"kind": kind, "key": key,
                                **matching((row, sham, peer, peer_sham)),
                                "signed": differences(row, peer),
                                "sham_adjusted": {k: v - baseline[k] for k, v in signed.items() if k in baseline}})
    result["comparisons"] = comparisons
    return result


def check(result):
    require(not result["flags"], f"Guest flags {result['flags']:#x}")
    cells = list(product((0, 320), range(2), range(2), range(2), range(2), range(len(SHAPES))))
    expected = [(0, *key) for key in cells] + [(1, *key) for key in reversed(cells)]
    actual = [tuple(row[k] for k in KEY) for row in result["rows"]]
    require(actual == expected, "Missing or out-of-order RSD1 visits")
    require(result["code"] == 0x801A8000 and not result["body"] & 31, "CPU scratch alignment")
    require([result[k] - result["body"] for k in ("offer", "load", "use", "fixed_close")] == [4, 16, 20, 32],
            "Unexpected access PCs")
    for number, row in enumerate(result["rows"]):
        require(not row["flags"] and all(value >= 0 for value in spans(row).values()),
                f"Invalid RSD1 observation in row {number}")
        require(row["status"] == result["base_status"] | (2 * row["exl"]), f"Wrong CP0 context in row {number}")
        require(bool(row["pre_use"]) == (row["shape"] == SHAPES.index("count-before-use")),
                f"Wrong pre-use stamp in row {number}")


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
