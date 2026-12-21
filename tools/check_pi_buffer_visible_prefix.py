#!/usr/bin/env python3
"""Decode PVP1 and compare PI prefix completion and CART_ADDR by beam phase."""

import argparse
from itertools import product
import json
from pathlib import Path

try:
    from .check_pi_buffer_video import bounds, compare, decode_capture, opening, pair
    from .check_pi_buffer_drain import difference
except ImportError:
    from check_pi_buffer_video import bounds, compare, decode_capture, opening, pair
    from check_pi_buffer_drain import difference

LENGTHS = (128, 512, 1024, 1168, 1536, 2048, 2560, 3072, 4096)
MODES = ("closed-h", "visible")
TAPS = (9120, 10264, 10312, 13680, 13728, 27328, 27424)


def schedule(profile, version):
    lengths = LENGTHS if version == 2 else tuple(length for length in LENGTHS if length != 2560)
    taps = TAPS if version == 2 else (9120, 9168, 10264, 10312, 13680, 13728)
    cells = [(length, launch, "poll", 0) for length, launch in product(lengths, range(2))]
    if profile:
        cells += [(4096, launch, "cart", target) for target, launch in product(taps, range(2))]
    else:
        cells = [cells[10], cells[14]] if version == 2 else [cells[2], cells[15]]
    order = []
    for visit in range(2 if profile else 1):
        reverse = bool(visit) ^ (profile == 2)
        for mode in (reversed(MODES) if reverse else MODES):
            reverse_cells = (mode == "visible") ^ reverse
            order.extend((visit, mode, *cell) for cell in (reversed(cells) if reverse_cells else cells))
    return order


def decode(raw):
    return decode_capture(raw, 2506, "PVP1", (0, 1, 2), schedule, (1, 2))


def tap_opening(a, b):
    if not a["tap"] or not b["tap"]:
        return None
    lo = max(a["tap"]["age"][0], b["tap"]["age"][0])
    hi = min(a["tap"]["age"][1], b["tap"]["age"][1])
    return (lo, hi) if lo <= hi else None


def contrasts(packet):
    arms = {(r["visit"], r["mode"], r["length"], r["launch"], r["target"]): r for r in packet["rows"]}
    pairs, tap_controls = [], []
    for (visit, mode, length, launch, target), row in arms.items():
        if row["flags"]:
            continue
        if mode == "visible":
            closed = arms.get((visit, "closed-h", length, launch, target))
            if closed and not closed["flags"]:
                paired = pair(closed, row)
                paired["ri_before"] = (closed["ri"][0], row["ri"][0])
                paired["tap_opening"] = tap_opening(closed, row) if paired["opening"] is not None else None
                if paired["tap_opening"] is None:
                    paired["progress"] = None
                pairs.append(paired)
        if target:
            quiet = arms.get((visit, mode, length, launch, 0))
            if quiet and not quiet["flags"]:
                tap_controls.append(dict(visit=visit, mode=mode, launch=launch, target=target,
                                         opening=opening(quiet, row), same_ri=quiet["ri"][0] == row["ri"][0],
                                         raw_pi=difference(row["irq_age"], quiet["irq_age"])))
    return pairs, tap_controls


def prefix_steps(pairs):
    """Subtract neighboring visible-minus-closed prefixes at a shared launch."""
    groups = {}
    for pair in pairs:
        if pair["probe"] == "poll" and pair["opening"] is not None:
            groups.setdefault((pair["visit"], pair["launch"]), []).append(pair)
    steps = []
    for (visit, launch), rows in groups.items():
        rows.sort(key=lambda r: r["length"])
        for previous, current in zip(rows, rows[1:]):
            lo = max(previous["opening"][0], current["opening"][0])
            hi = min(previous["opening"][1], current["opening"][1])
            if lo <= hi:
                steps.append(dict(visit=visit, launch=launch, opening=(lo, hi),
                                  lengths=(previous["length"], current["length"]),
                                  same_ri=len(set(previous["ri_before"] + current["ri_before"])) == 1,
                                  count=difference(current["raw_pi"], previous["raw_pi"])))
    return steps


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    failed = False
    for path in args.packet:
        packet = decode(path.read_bytes())
        pairs, tap_controls = contrasts(packet)
        cross = compare(reference, packet) if reference is not None else []
        reference = packet if reference is None else reference
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs,
                                  prefix_steps=prefix_steps(pairs), tap_minus_no_tap=tap_controls,
                                  minus_first=cross)))
            continue
        matched = sum(p["opening"] is not None for p in pairs)
        print(f"{path}: {packet['complete']}/{packet['expected']} flags {packet['flags']:#x}, "
              f"{matched}/{len(pairs)} launch-matched pairs")
        for launch, length in product(range(2), LENGTHS):
            rows = [r for r in packet["rows"]
                    if (r["launch"], r["length"], r["probe"]) == (launch, length, "poll")]
            if rows:
                absolute = [bounds([r["irq_age"] for r in rows if r["mode"] == mode]) for mode in MODES]
                signed = [p["raw_pi"] for p in pairs if p["opening"] is not None and
                          (p["launch"], p["length"], p["probe"]) == (launch, length, "poll")]
                print(f"  phase {launch}, {length:4} bytes  closed/visible {absolute}  signed {signed}")
        for p in pairs:
            if p["probe"] == "cart":
                print(f"  visit {p['visit']}, phase {p['launch']}, CART_ADDR +{p['target']} "
                      f"tap aperture {p['tap_opening']}, signed progress {p['progress']}, IRQ {p['raw_pi']}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
