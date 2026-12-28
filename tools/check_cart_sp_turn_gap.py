#!/usr/bin/env python3
"""Decode #2471 CGT1 and report signed store/read interactions in CPU clocks."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_cart_vi_store import DOM1, ROW, STRIDE, VI, aperture, decode_rows, valid_row
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s95I")
LATENCIES = (0x40, 0x41, 0x42)
PHASES = range(6)
SOURCES = {"vi": (0xa4400000, 0), "dmem": (0xa4000f6c, 0x5dc03791), "mi": (0xa4300004, 0x02020102)}
STORE_VALUE = 0x5a37c498
SHAPES = [(source, gap, load, store) for source, gap, load, store in product(SOURCES, range(2), range(2), range(2))]
SHAPES += [("tail", gap, 0, store) for gap, store in product(range(2), repeat=2)]
PLAN = [dict(lat=lat, source=source, gap=gap, load=load, store=store, phase=phase,
             variant=(8 + gap * 2 + store) if source == "tail" else (gap * 4 + load * 2 + store))
        for lat, (source, gap, load, store), phase in product(LATENCIES, SHAPES, PHASES)]
PERSIST_LATENCIES = LATENCIES[:2]
PERSIST_SHAPES = [(source, gap, 0, load, store, gap * 4 + load * 2 + store)
                  for source, gap, load, store in product(SOURCES, range(5), range(2), range(2))]
PERSIST_SHAPES += [("mi", 1, 1, load, store, 20 + load if store else 8 + load * 2)
                   for load, store in product(range(2), repeat=2)]
PERSIST_PLAN = [dict(lat=lat, source=source, gap=gap, shift=shift, load=load, store=store, phase=phase, variant=variant)
                for lat, (source, gap, shift, load, store, variant), phase in product(PERSIST_LATENCIES, PERSIST_SHAPES, PHASES)]
WINDOWS = ("entry_count", "body_count", "return_count", "clocks")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"]) != (0, 2471) or mailbox["raw_magic"] not in ("CGT1", "CTP1"):
            raise ValueError("Expected a #2471 CGT1 or CTP1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated cartridge store gap header")
    magic, version, profile, expected, complete, flags, stride, rom, bias, origin, *extra = HEADER.unpack_from(data)
    persist = magic == b"CTP1"
    plan, profiles = (PERSIST_PLAN, (10, 11)) if persist else (PLAN, (8, 9))
    if (magic not in (b"CGT1", b"CTP1") or version != 1 or profile not in profiles or expected != len(plan)
            or complete > expected or stride != ROW.size or len(data) != HEADER.size + complete * stride
            or mailbox and (mailbox["parameter"] != profile or mailbox["raw_magic"].encode("ascii") != magic)):
        raise ValueError("Invalid cartridge store gap layout or selector")
    tag = magic.decode("ascii")
    return dict(tag=tag, profile=profile, expected=expected, complete=complete, flags=flags, rom=rom, bias=bias, origin=origin,
                identity=tuple(extra[:5]), vi=tuple(extra[5:10]), mi_version=extra[10], domain_set=extra[11],
                original=tuple(extra[12:20]), restored=tuple(extra[20:28]),
                active=[tuple(extra[k:k + 8]) for k in range(28, 52, 8)],
                closed=[tuple(extra[k:k + 8]) for k in range(52, 76, 8)],
                saved_imem=tuple(extra[76:84]), dmem=tuple(extra[84:86]),
                mailbox=mailbox, rows=decode_rows(data[HEADER.size:], plan, profile == profiles[1], tag))


def check(packet):
    tag = packet["tag"]
    persist = tag == "CTP1"
    lats = PERSIST_LATENCIES if persist else LATENCIES
    if (packet["flags"] or packet["complete"] != packet["expected"] or not passing_result(packet["mailbox"])
            or packet["vi"] != VI or packet["mi_version"] != SOURCES["mi"][1] or packet["domain_set"] != 1
            or packet["original"] != packet["restored"] or packet["active"] != packet["closed"]
            or packet["dmem"][0] != packet["dmem"][1] or packet["rom"] % 512
            or not 0x10000000 <= packet["rom"] < 0x14000000 or packet["bias"] % 48 or not 0 <= packet["bias"] < STRIDE):
        raise ValueError(f"{tag} incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for lat, timing in zip(lats, packet["active"][:len(lats)], strict=True):
        if timing != (lat, *DOM1[1:], *packet["original"][4:]):
            raise ValueError(f"{tag} incorrect LAT {lat:#x} tuple")
    if any(any(timing) for timing in packet["active"][len(lats):]):
        raise ValueError(f"{tag} unexpected extra LAT tuple")
    for r in packet["rows"]:
        address, value = SOURCES["vi" if r["source"] == "tail" else r["source"]]
        entry = packet["rom"] + 0xa0000000 + r["variant"] * STRIDE
        settled = tuple(STORE_VALUE if r["store"] and i == 2 else 0xd04a1e83 ^ (0x231 * i) for i in range(8))
        if (not valid_row(r, packet["origin"]) or r["beam"] != (0, 0) or r["entry"] != entry
                or r["addresses"] != (address,) * 4 or r["expected"] != (STORE_VALUE, value, 0, r["phase"] if persist else 0)
                or r["reads"] != r["expected"] or r["settled"] != settled):
            raise ValueError(f"{tag} row {r['cell']} failed")
    for phase in PHASES:
        if aperture([r for r in packet["rows"] if r["phase"] == phase]) is None:
            raise ValueError(f"{tag} phase {phase} failed to match RI")


def signed(active, control):
    return {key: active[key] - control[key] for key in WINDOWS}


def contrasts(packet):
    rows = {(r["lat"], r["source"], r["gap"], r.get("shift", 0), r["phase"], r["load"], r["store"]): r
            for r in packet["rows"]}
    cohorts = dict.fromkeys(key[:5] for key in rows)
    result = []
    for key in sorted(cohorts):
        lat, source, gap, shift, phase = key
        arms = [rows.get((*key, load, store)) for load, store in product(range(1 if source == "tail" else 2), range(2))]
        if any(r is None for r in arms):
            continue
        contrast = dict(lat=lat, source=source, gap=gap, shift=shift, phase=phase, bank_age=aperture(arms),
                        store=signed(arms[1], arms[0]))
        if source != "tail":
            contrast["load"] = signed(arms[2], arms[0])
            contrast["store_given_load"] = signed(arms[3], arms[2])
            contrast["interaction"] = signed(contrast["store_given_load"], contrast["store"])
        result.append(contrast)
    return result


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
        packet["contrasts"] = contrasts(packet)
        packets.append(packet)
        if not args.json:
            print(f"{path}: {packet['tag']} selector {packet['profile']}, {packet['complete']}/{packet['expected']} visits, "
                  f"flags {packet['flags']:#x}")
            for row in packet["contrasts"]:
                if row["bank_age"] is None:
                    continue
                interaction = "" if row["source"] == "tail" else f" interaction {row['interaction']['clocks']:+3}"
                print(f"LAT {row['lat']:02x} {row['source']:4} gap {row['gap']} shift {row['shift']} phase {row['phase']} "
                      f"SW {row['store']['clocks']:+3}{interaction}")
    if args.json:
        print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
