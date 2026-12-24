"""Decode exact CPU-clock prefixes of the #1018 parser and weighted walk."""

import argparse
from collections import defaultdict
from pathlib import Path
from struct import Struct

try:
    from .check_icache_index_restart import cycles, launch_phase, relative
except ImportError:
    from check_icache_index_restart import cycles, launch_phase, relative

HEADER = Struct(">4s3I")
ROW = Struct(">20I")
WEIGHTED_STEPS = {1: (2, 3, 63, 64, 65), 2: (1, 2, 3, 63, 64, 65, 66)}


def schedule(version):
    return ([(0, arm, length) for length in (1, 2) for arm in range(2)] +
            [(1, arm, length) for length in WEIGHTED_STEPS[version] for arm in range(4)])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated WPR1 header")
    magic, version, complete, expected = HEADER.unpack_from(raw)
    if magic != b"WPR1" or version not in WEIGHTED_STEPS:
        raise ValueError("Unknown WPR1 layout")
    cells = schedule(version)
    if complete != expected or expected != 12 * len(cells):
        raise ValueError("Incomplete or unknown WPR1 layout")
    if len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid WPR1 packet size")
    timings = defaultdict(set)
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        order, kind, arm, phase, flags, clocks, origin, length = row[:8]
        cell = i if i < complete // 2 else complete - 1 - i
        if (order, phase, (kind, arm, length)) != (i // (complete // 2), cell % 6, cells[cell // 6]):
            raise ValueError(f"Unexpected WPR1 visit at row {i}")
        stamp, lo, hi, ri = row[8:14], row[14], row[15], row[-1]
        if (flags or cycles(stamp) != clocks or launch_phase(stamp[:3], origin) != phase
                or not hi or relative(hi, lo) > 128 or not 192 <= relative(stamp[2], hi) <= 256
                or relative(stamp[-1], lo) >= 2600 or (ri & 0x30000) != 0x30000):
            raise ValueError(f"Invalid WPR1 timing or data witness at row {i}")
        timings[kind, arm, length, phase].add(clocks)
    return timings


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    timings = decode(args.packet.read_bytes())
    print("kind      arm   groups/steps   CPU clocks by opening phase")
    for kind, arm, length in sorted({key[:3] for key in timings}):
        values = ["..".join(map(str, sorted(timings[kind, arm, length, p]))) for p in range(6)]
        print(f"{'weighted' if kind else 'parser':8}  {arm:3}  {length:12}   " + " ".join(values))


if __name__ == "__main__":
    main()
