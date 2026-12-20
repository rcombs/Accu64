#!/usr/bin/env python3
"""Decode RZB1 and pair depth span timing by actual launch brackets."""

import argparse
from itertools import product
import json
from pathlib import Path

try:
    from .check_rdp_retained_z import compare, decode as decode_retained, key, SHAPES
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_rdp_retained_z import compare, decode as decode_retained, key, SHAPES
    from scope_mailbox import decode as decode_mailbox


LEFT = (48, 52, 60, 64, 76)
EQUAL, SLOPE, PITCH, LENGTH = (30, 35, 36, 38)
ARMS = 44
COMPACT = (EQUAL, EQUAL + 1, EQUAL + 3)
PLACES = ("shared", "split")
OBSERVERS = ("current", "irq")


def geometry(shape, variant):
    if shape or variant >= ARMS:
        raise ValueError("Invalid RZB1 geometry")
    x, y, width, rows, pitch, draws = 48, 12, 32, 32, 256, 8
    straight = not (variant == SLOPE or variant >= LENGTH + 3)
    if variant < EQUAL:
        phase, endpoint, cut = variant // 6, variant // 3 % 2, variant % 3
        x = LEFT[phase]
        width = 95 + endpoint * 16 + cut - x
        family = ("32-byte edge", "64-byte edge")[endpoint]
    elif variant < SLOPE:
        x = LEFT[variant - EQUAL]
        family = "equal width"
    elif not straight:
        x, y, width, rows = SHAPES[0]
        family = "sloping reference"
    elif variant < LENGTH:
        x = LEFT[0 if variant == PITCH else 3]
        pitch, family = 260, "pitch step"
    else:
        family = "straight length"
    if variant >= LENGTH:
        draws = (1, 2, 16)[(variant - LENGTH) % 3]
    return dict(shape="straight" if straight else "A", footprint=(x, y, width, rows), draws=draws,
                pitch=pitch, family=family, straight=straight)


def footprint_counts(x, y, width, height, pitch, address, include_right_edge=False):
    """Count blocks touched by the span or by its nominal right edge."""
    first = [address + 2 * (row * pitch + x) for row in range(y, y + height)]
    last = [left + width * 2 - (not include_right_edge) for left in first]
    return {size: sum(z // size - a // size + 1 for a, z in zip(first, last, strict=True)) for size in (4, 8, 32, 64)}


def decode(raw):
    box = None
    if raw[:4] == b"ASMB":
        box, raw = decode_mailbox(raw)
        if (box["id"], box["status"], box["raw_magic"]) != (2480, 0, "RZB1"):
            raise ValueError("Expected a #2480 RZB1 mailbox")
    data = decode_retained(raw, expected_magic=0x525a4231, geometry=geometry)
    if box is not None and box["parameter"] != data["profile"]:
        raise ValueError("RZB1 mailbox profile mismatch")
    arms = list(product(range(ARMS), PLACES, OBSERVERS)) if data["profile"] else [(i, "shared", "irq") for i in COMPACT]
    visits = 2 if data["profile"] else 1
    schedule = [(v, *k) for v in range(visits) for k in (reversed(arms) if v else arms)]
    if len(schedule) != data["expected"]:
        raise ValueError("Invalid RZB1 visit count")
    for r, k in zip(data["rows"], schedule):
        if (r["visit"], r["variant"], r["place"], r["observer"]) != k:
            raise ValueError("Unexpected RZB1 visit order")
        x, y, _, _ = r["footprint"]
        for plane in ("color", "z"):
            r[f"{plane}_left_phase"] = (r[plane] + 2 * (y * r["pitch"] + x)) % 64
        if r["straight"]:
            r["painted_pixels"] = r.pop("painted_words")
            r["depth_pixels"] = r.pop("depth_words")
            args = (*r["footprint"], r["pitch"])
            r["color_blocks"] = footprint_counts(*args, r["color"])
            r["depth_blocks"] = footprint_counts(*args, r["z"])
            r["color_blocks_through_edge"] = footprint_counts(*args, r["color"], include_right_edge=True)
            r["depth_blocks_through_edge"] = footprint_counts(*args, r["z"], include_right_edge=True)
    return data


def contrasts(data):
    rows = {(r["visit"], r["variant"], r["place"], r["observer"]): r for r in data["rows"]}
    matches = []
    for (visit, variant, place, observer), r in rows.items():
        controls = []
        if variant < EQUAL and variant % 3:
            controls.append(("next-endpoint", variant - 1, place, observer))
        elif EQUAL < variant < SLOPE:
            controls.append(("equal-width-minus-phase-0", EQUAL, place, observer))
            if variant in (EQUAL + 1, EQUAL + 2, EQUAL + 4):
                controls.append(("equal-width-minus-phase-32", EQUAL + 3, place, observer))
        elif PITCH <= variant < LENGTH:
            controls.append(("pitch-step-minus-fixed", EQUAL + (3 if variant == PITCH + 1 else 0), place, observer))
        elif variant >= LENGTH:
            prior = (None, variant - 1, EQUAL if variant < LENGTH + 3 else SLOPE)[(variant - LENGTH) % 3]
            if prior is not None:
                controls.append(("length-minus-shorter", prior, place, observer))
        if variant in (EQUAL, SLOPE):
            controls.append(("eight-minus-two", LENGTH + (4 if variant == SLOPE else 1), place, observer))
        if observer == "irq":
            controls.append(("irq-minus-current", variant, place, "current"))
        if place == "split":
            controls.append(("split-minus-shared", variant, "shared", observer))
        for label, form, side, port in controls:
            if (previous := rows.get((visit, form, side, port))) and (match := compare(previous, r)):
                matches.append(dict(contrast=label, **match))
    return matches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    base = None
    fail = False
    for path in args.raw:
        d = decode(path.read_bytes())
        matches = contrasts(d)
        cross = [m for r in d["rows"] if base and key(r) in base and (m := compare(base[key(r)], r))]
        if base is None:
            base = {key(r): r for r in d["rows"]}
        fail |= bool(d["flags"]) or d["count"] != d["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **d, signed=matches, minus_first=cross)))
        else:
            print(f"{path}: {d['count']}/{d['expected']} visits, flags {d['flags']:#x}, "
                  f"{len(matches)} signed comparisons, {len(cross)} cross-boot matches")
            for r in d["rows"]:
                if r["flags"]:
                    print("first failed row", key(r), f"flags {r['flags']:#x}", r["footprint"],
                          r.get("painted_pixels"), r.get("depth_pixels"), r["pending"], r["status"],
                          r["anchor_color"], r["anchor_z"])
                    break
    return int(fail)


if __name__ == "__main__":
    raise SystemExit(main())
