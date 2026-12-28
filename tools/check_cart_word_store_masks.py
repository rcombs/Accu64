#!/usr/bin/env python3
"""Decode #2471 CWM1 and report phase-matched store-mask contrasts."""

import argparse
from itertools import product
import json
from pathlib import Path

from check_cart_vi_store import CACHED, REGS, ROUTES, STRIDE, aperture, check_state, decode_packet, valid_row


STORE_MASKS = (0, 1, 2, 8, 3, 7, 15, 12, 5)
VARIANTS = tuple(product((15, 0), STORE_MASKS)) + ((13, 0), (13, 1))
SHAPES = [("control", "imem", i) for i in range(len(VARIANTS))]
SHAPES += [(reg, sink, i) for (reg, sink), i
           in product((("control", "dmem"), ("pi_status", "imem")), (0, 1, 6))]
PHASES = range(6)
PLAN = [dict(route=route, reg=reg, sink=sink, variant=i, loads=VARIANTS[i][0], stores=VARIANTS[i][1], phase=phase)
        for route, (reg, sink, i), phase in product(ROUTES, SHAPES, PHASES)]
WINDOWS = ("entry_count", "body_count", "return_count", "clocks")


def decode(data):
    return decode_packet(data, "CWM1", (6, 7), PLAN)


def check(packet):
    check_state(packet, "CWM1")
    for r in packet["rows"]:
        cart_pc = packet["rom"] + 0xa0000000 + r["variant"] * STRIDE
        expected = r["pi"][0] if r["reg"] == "pi_status" else 0
        settled = tuple(expected if 2 <= i < 6 and r["stores"] & (1 << (i - 2))
                        else 0xd04a1e83 ^ (0x231 * i) for i in range(8))
        if (not valid_row(r, packet["origin"]) or r["entry"] != (cart_pc if r["route"] == "cartridge" else CACHED)
                or r["addresses"] != (REGS[r["reg"]],) * 4 or r["expected"] != (expected,) * 4
                or r["reads"] != r["expected"] or r["settled"] != settled):
            raise ValueError(f"CWM1 row {r['cell']} failed")
    for route, phase in product(ROUTES, PHASES):
        rows = [r for r in packet["rows"] if (r["route"], r["phase"]) == (route, phase)]
        if aperture(rows) is None:
            raise ValueError(f"CWM1 {route} phase {phase} failed to match RI")


def signed(active, baseline):
    return {key: active[key] - baseline[key] for key in WINDOWS}


def comparisons(packet):
    rows = packet["rows"]
    index = {(r["route"], r["reg"], r["sink"], r["loads"], r["stores"], r["phase"]): r for r in rows}
    stores = []
    for r in rows:
        if not r["stores"]:
            continue
        key = (r["route"], r["reg"], r["sink"], r["loads"], 0, r["phase"])
        base = index.get(key)
        if base is not None:
            stores.append(dict(cell=r["cell"], base=base["cell"], bank_age=aperture((r, base)), delta=signed(r, base)))
    after_first = []
    for route, phase in product(ROUTES, PHASES):
        keys = [(route, "control", "imem", loads, mask, phase) for loads, mask in product((15, 13), (0, 1))]
        if all(key in index for key in keys):
            full_base, full_store, omit_base, omit_store = group = [index[key] for key in keys]
            full, omit = signed(full_store, full_base), signed(omit_store, omit_base)
            after_first.append(dict(route=route, phase=phase, bank_age=aperture(group),
                                    full=full, omitted=omit, full_minus_omitted=signed(full, omit)))
    return stores, after_first


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--raw", action="store_true", help="Export measurements even if the ROM verdict fails")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        packet = decode(path.read_bytes())
        if not args.raw:
            check(packet)
        packet["store_delta"], packet["next_load_interaction"] = comparisons(packet)
        packets.append(packet)
        if not args.json:
            print(f"{path}: CWM1 selector {packet['profile']}, {packet['complete']}/{packet['expected']} visits, "
                  f"flags {packet['flags']:#x}")
            by_cell = {r["cell"]: r for r in packet["rows"]}
            for row in packet["store_delta"]:
                r = by_cell[row["cell"]]
                if row["bank_age"] is None:
                    continue
                d = row["delta"]
                print(f"{r['route']:9} {r['reg']:9} {r['sink']} phase {r['phase']} "
                      f"LW {r['loads']:04b} SW {r['stores']:04b}  "
                      f"body {d['body_count']:+3} Count, enclosing {d['clocks']:+3} CPU clocks")
    if args.json:
        print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
