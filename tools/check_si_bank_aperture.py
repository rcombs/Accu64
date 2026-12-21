#!/usr/bin/env python3
"""Decode the fixed-ring SI contention and publication visits."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


ID = 2517
MAGIC = 0x53424131
HEADER = Struct(">21I")
CUT = Struct(">10I")
BUS = Struct(">5I")
ROW_BYTES = 100
WATCH_BYTES = 764
STATE_CAPACITY = 32
WATCH_CAPACITY = 18
PLACES = ("same_page", "same_region", "other_region")
WATCH_KINDS = ("first", "last", "state")
SCOUT_WINDOWS = ("early", *(f"{edge}_{offset:+d}" for edge in ("first", "last")
                            for offset in (-160, -80, 0, 80, 160)), "settled")
TAPS = (-128, -64, 0, 64, 128)
WINDOWS = ("early", *(f"first_{offset:+d}" for offset in TAPS),
           "quarter", "half", "three_quarters", *(f"last_{offset:+d}" for offset in TAPS), "settled")


def elapsed(start, end):
    return (end - start) & 0xffffffff


def cut(raw, offset):
    ring, phase, age, kind, offer_lo, offer_hi, opening, close, final, ri = CUT.unpack_from(raw, offset)
    return dict(ring=ring, phase=phase, age=age, kind=kind, offer=[offer_lo, offer_hi],
                opening=opening, close=close, elapsed=elapsed(opening, close), final=final, ri=ri,
                open_age=[elapsed(offer_hi, opening), elapsed(offer_lo, opening)],
                close_age=[elapsed(offer_hi, close), elapsed(offer_lo, close)])


def bus(raw, offset):
    return dict(zip(("lo", "hi", "cursor", "status", "mi"), BUS.unpack_from(raw, offset)))


def decode(raw):
    if len(raw) < HEADER.size + WATCH_BYTES * WATCH_CAPACITY:
        raise ValueError("Truncated SBA1 packet")
    (magic, version, argument, count, watches, flags, stride, watch_stride,
     ring, same, near, other, code, offer, full, short, control, h_start,
     v_start, ri_start, ri_end) = HEADER.unpack_from(raw)
    if magic != MAGIC or version not in (1, 2) or stride != ROW_BYTES or watch_stride != WATCH_BYTES:
        raise ValueError("Invalid SBA1 header")
    windows = SCOUT_WINDOWS if version == 1 else WINDOWS
    if argument not in (0, 1, 2) or count > 12 * (8 + len(windows)) or watches > WATCH_CAPACITY:
        raise ValueError("Invalid SBA1 selection or row count")
    watch_offset = HEADER.size + (4 if version == 2 else 0)
    row_offset = watch_offset + WATCH_BYTES * WATCH_CAPACITY
    if len(raw) != row_offset + count * stride:
        raise ValueError("Invalid SBA1 packet size")
    initial_status = Struct(">I").unpack_from(raw, HEADER.size)[0] if version == 2 else None
    observers = []
    for i in range(watches):
        base = watch_offset + i * watch_stride
        order, place, kind, failed, samples = Struct(">5I").unpack_from(raw, base)
        if order > 1 or place >= len(PLACES) or kind >= len(WATCH_KINDS) or samples > STATE_CAPACITY:
            raise ValueError("Invalid SBA1 observer metadata")
        old_lo, new_lo, new_hi, old_hi, a, b = Struct(">6I").unpack_from(raw, base + 60)
        observers.append(dict(order=order, place=PLACES[place], observer=WATCH_KINDS[kind],
                              flags=failed, cut=cut(raw, base + 20), old=[old_lo, old_hi],
                              new=[new_lo, new_hi], publication=[old_lo, new_hi], words=[a, b],
                              state=[bus(raw, base + 84 + j * BUS.size) for j in range(samples)],
                              final=bus(raw, base + 724), ack=bus(raw, base + 744)))
    rows = []
    for i in range(count):
        base = row_offset + i * stride
        order, place, index, active, failed = Struct(">5I").unpack_from(raw, base)
        c = cut(raw, base + 20)
        if (order > 1 or place >= len(PLACES) or active > 1
                or c["kind"] not in (0, 1) or index >= (len(windows) if c["kind"] else 8)):
            raise ValueError("Invalid SBA1 timing metadata")
        window = windows[index] if c["kind"] else f"full_{index}"
        rows.append(dict(order=order, place=PLACES[place], window=window, active=bool(active),
                         flags=failed, cut=c, final=bus(raw, base + 60), ack=bus(raw, base + 80)))
    return dict(sha256=sha256(raw).hexdigest(), version=version, argument=argument, flags=flags, ring=ring,
                destinations=dict(zip(PLACES, (same, near, other))),
                pcs=dict(code=code, offer=offer, full=full, short=short),
                vi=dict(control=control, h_start=h_start, v_start=v_start),
                ri=[ri_start, ri_end], initial_status=initial_status, rows=rows, observers=observers)


def pair_rows(report):
    groups = {}
    for row in report["rows"]:
        key = row["order"], row["place"], row["window"]
        pair = groups.setdefault(key, {})
        if row["active"] in pair:
            raise ValueError("Duplicate SBA1 timing arm")
        pair[row["active"]] = row
    for (order, place, window), pair in groups.items():
        if len(pair) != 2 or any(r["flags"] for r in pair.values()):
            continue
        dry, active = (pair[arm]["cut"] for arm in (False, True))
        if (dry["phase"], dry["age"], dry["kind"]) != (active["phase"], active["age"], active["kind"]):
            raise ValueError("Mismatched SBA1 timing arms")
        yield dict(order=order, place=place, window=window, age=dry["age"], phase=dry["phase"],
                   absolute=[dry["elapsed"], active["elapsed"]],
                   delta=active["elapsed"] - dry["elapsed"], open_age=[dry["open_age"], active["open_age"]],
                   close_age=[dry["close_age"], active["close_age"]], ri=[dry["ri"], active["ri"]])


def check(report):
    windows = SCOUT_WINDOWS if report["version"] == 1 else WINDOWS
    all_rows = 12 * (8 + len(windows)) if report["argument"] else 48
    all_watches = WATCH_CAPACITY if report["argument"] or report["version"] == 2 else 0
    if (report["flags"] or len(report["rows"]) != all_rows or len(report["observers"]) != all_watches
            or len(list(pair_rows(report))) != all_rows // 2):
        raise ValueError("Incomplete or failing SBA1 arms")
    keys = {(w["order"], w["place"], w["observer"]) for w in report["observers"] if not w["flags"]}
    if len(keys) != all_watches:
        raise ValueError("Missing or failing SBA1 observer")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["pairs"] = list(pair_rows(report))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
