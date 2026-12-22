#!/usr/bin/env python3
"""Decode the PPH1 precursor, posted stores and cold redirect packet."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

ID = 2530
HEADER = Struct(">34I")
ROW = Struct(">45I")
MASK = (1 << 32) - 1


def elapsed(start, end):
    return (end - start) & MASK


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PPH1 header")
    h = HEADER.unpack_from(raw)
    magic, version, argument, count, expected, stride, flags = h[:7]
    if (magic, version, stride) != (0x50504831, 1, ROW.size) or argument not in (0, 1, 2):
        raise ValueError("Invalid PPH1 header")
    if expected != (384 if argument else 192) or count > expected or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Invalid PPH1 packet length")
    seen = set()
    rows = []
    for r in ROW.iter_unpack(raw[HEADER.size:]):
        visit, lead, requested, replace, settled, conflict, posted, error, cycles, prefix, phase, ri_before = r[:12]
        if (visit > 1 or lead not in ((384, 1024) if argument else (384,)) or
                requested >= 6 or phase >= 6 or max(replace, settled, conflict, posted) > 1):
            raise ValueError("Invalid PPH1 arm")
        key = visit, lead, requested, replace, settled, conflict, posted
        if key in seen:
            raise ValueError("Duplicate PPH1 arm")
        seen.add(key)
        counts = r[13:19]
        near, launch, slot, edge_lo, edge_hi, gate, ri = r[19:26]
        half = 3 + 64 * settled - elapsed(near, launch)
        if not error and (half not in (0, 1) or phase != (2 * (elapsed(r[12], launch) % 3) + half) % 6):
            raise ValueError("Invalid PPH1 launch phase")
        rows.append(dict(visit=visit, lead=lead, requested=requested, replace=bool(replace), settled=bool(settled),
                         conflict=bool(conflict), posted=2 * posted, flags=error, cycles=cycles, prefix=prefix,
                         phase=phase, half=half, counts=counts, near=near, launch=launch, slot=slot,
                         edge=[edge_lo, edge_hi], gate=gate, ri=[ri_before, ri],
                         aperture=[elapsed(edge_hi, launch), elapsed(edge_lo, launch)],
                         prefix_aperture=[elapsed(edge_hi, counts[2]), elapsed(edge_lo, counts[2])],
                         slot_count=elapsed(launch, slot), destination_count=elapsed(slot, counts[3]),
                         tags=[r[26:31], r[31:36]], primes=r[36:39], backing=r[39:43], marker=r[43], done=r[44]))
    return dict(sha256=sha256(raw).hexdigest(), argument=argument, complete=count, expected=expected, flags=flags,
                pcs=dict(zip(("runner", "settle", "launch", "slots", "entry", "follower", "destination", "stamp"),
                             h[7:15])),
                data=dict(zip(("demand", "victim", "precursor", "precursor_victim", "sink"), h[15:20])),
                primes=h[20:24], ri=h[24:26], vi=h[26:32], origin=h[32], ticks=h[33], rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"] or any(row["flags"] for row in packet["rows"]):
        raise ValueError("Incomplete or failing PPH1 capture")


def opening(rows):
    lo = max(row["aperture"][0] for row in rows)
    hi = min(row["aperture"][1] for row in rows)
    return [lo, hi] if lo <= hi and len({row["phase"] for row in rows}) == 1 else None


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"]:
            group = groups[row["visit"], row["lead"], row["phase"]]
            group.setdefault((row["replace"], row["settled"], row["conflict"], row["posted"]), []).append(row)
    # Each quartet holds the other two axes fixed and compares posting
    # against one precursor or sink treatment at the realized phase.
    names = ("replacement", "settling", "sink")
    for (visit, lead, phase), arms in sorted(groups.items()):
        for axis, name in enumerate(names):
            other = [i for i in range(3) if i != axis]
            for fixed in product((False, True), repeat=2):
                key = [False] * 3
                for index, value in zip(other, fixed):
                    key[index] = value
                keys = [(*key, 0), (*key, 2)]
                key[axis] = True
                keys.extend(((*key, 0), (*key, 2)))
                if not all(k in arms for k in keys):
                    continue
                for rows in product(*(arms[k] for k in keys)):
                    yield compare(rows, visit, lead, phase, name, dict(zip((names[i] for i in other), fixed)))


def compare(rows, visit, lead, phase, axis, fixed):
    a, b, c, d = (r["cycles"] for r in rows)
    return dict(visit=visit, lead=lead, phase=phase, axis=axis, fixed=fixed, aperture=opening(rows),
                requested=[row["requested"] for row in rows],
                cycles=[a, b, c, d], baseline_change=c - a, posted_change=d - b,
                posting_base=b - a, posting_treatment=d - c, interaction=(d - c) - (b - a))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    opts = parser.parse_args()
    try:
        packet = decode(opts.packet.read_bytes())
        if opts.check:
            check(packet)
        packet["contrasts"] = list(contrasts(packet))
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
