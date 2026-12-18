"""Decode IVP1 and compare I-cache fills at matching demand apertures."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">37I")
ROW = struct.Struct(">28I")
ENTRIES = (0, 8, 24)
PRIMES = ("target page", "other page")
STATES = ("resident", "same region", "other region", "invalid")
MASK = (1 << 32) - 1


def relative(a, b):
    return (a - b) & MASK


def phase(stamps):
    half = relative(stamps[1], stamps[0]) - 1
    if half not in (0, 1) or relative(stamps[2], stamps[0]) != 4:
        return None
    return (2 * (stamps[2] % 3) + half) % 6


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated IVP1 header")
    h = HEADER.unpack_from(raw)
    magic, version, size, complete, flags, elapsed = h[:6]
    runner, offer, close, target, near, far, helper_bytes, visits, phases = h[6:15]
    if (magic, version, size, helper_bytes, visits, phases) != (0x49565031, 1, ROW.size, 64, 2, 6):
        raise ValueError("Unknown IVP1 packet layout")
    order = list(product(range(len(ENTRIES)), range(len(PRIMES)), range(phases), range(len(STATES))))
    expected = [(visit, *cell) for visit in range(visits) for cell in (reversed(order) if visit else order)]
    if complete > len(expected) or HEADER.size + ROW.size * complete != len(raw):
        raise ValueError("Invalid IVP1 packet length")

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, entry, prime, requested, state, cycles, row_flags = words[:7]
        if (visit, entry, prime, requested, state) != expected[index]:
            raise ValueError(f"Unexpected IVP1 visit at row {index}")
        s = words[7:]
        stamp, edge = s[6:12], s[14:16]
        rows.append(dict(visit=visit, entry=ENTRIES[entry], prime=prime, phase=requested, state=state,
                         cycles=cycles, flags=row_flags, prime_addr=s[0], prime_stamp=s[1:4],
                         prime_return=s[4], prime_data=s[5], stamp=stamp, beam=s[12:14],
                         edge=edge, ri=s[16:18], tags=s[18:20], marker=s[20],
                         demand_phase=phase(stamp),
                         age=(relative(stamp[2], edge[1]), relative(stamp[2], edge[0])),
                         prime_count=relative(s[4], s[3])))
    video_names = ("control", "origin", "width", "h_start", "v_start", "h_sync", "v_sync",
                   "leap", "x_scale", "y_scale", "busy")
    return dict(complete=complete, expected=len(expected), flags=flags, elapsed_count=elapsed,
                runner=runner, offer=offer, close=close, target=target, near=near, far=far,
                video=[dict(zip(video_names, h[start:start+11])) for start in (15, 26)], rows=rows)


def signed(rows, axis, low, high):
    """Pair fixed axes, actual Count phase, and intersecting edge-relative ages."""
    axes = ("visit", "entry", "prime", "state", "demand_phase")
    keys = tuple(key for key in axes if key != axis)
    by_cohort = {}
    for row in rows:
        if not row["flags"] and row["demand_phase"] is not None:
            key = tuple(row[k] for k in keys)
            by_cohort.setdefault(key, []).append(row)
    pairs = []
    for key, group in by_cohort.items():
        found = []
        for a, b in product((r for r in group if r[axis] == low), (r for r in group if r[axis] == high)):
            lo, hi = max(a["age"][0], b["age"][0]), min(a["age"][1], b["age"][1])
            if lo <= hi:
                found.append((a, b, lo, hi))
        for a, b, lo, hi in found:
            pairs.append(dict(zip(keys, key)) | dict(open_age=(lo, hi),
                low_phase=a["phase"], high_phase=b["phase"], cycles=b["cycles"] - a["cycles"],
                prime_count=b["prime_count"] - a["prime_count"]))
    return pairs


def span(numbers):
    lo, hi = min(numbers), max(numbers)
    return str(lo) if lo == hi else f"{lo}..{hi}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        rows = data["rows"]
        deltas = {
            "other-page minus target-page": signed(rows, "prime", 0, 1),
            "other-region minus same-region": signed(rows, "state", 1, 2),
            "invalid minus same-region": signed(rows, "state", 1, 3),
            "entry-8 minus entry-0": signed(rows, "entry", 0, 8),
            "entry-24 minus entry-0": signed(rows, "entry", 0, 24),
        }
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=deltas)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}, "
              f"{data['elapsed_count']} Count")
        print("entry  prime page   I-cache tag      demand CPU cycles  phase")
        for entry, prime, state in product(ENTRIES, range(len(PRIMES)), range(len(STATES))):
            visits = [r for r in rows if (r["entry"], r["prime"], r["state"]) == (entry, prime, state)]
            if visits:
                phases = sorted({r["demand_phase"] for r in visits if r["demand_phase"] is not None})
                print(f"{entry:>5}  {PRIMES[prime]:11}  {STATES[state]:16} {span([r['cycles'] for r in visits]):>9}"
                      f"       {','.join(map(str, phases))}")
        for label, pairs in deltas.items():
            if pairs:
                print(f"{label}: {span([p['cycles'] for p in pairs])} CPU cycles over {len(pairs)} pairs")
            else:
                print(f"{label}: no intersecting same-phase pairs")


if __name__ == "__main__":
    main()
