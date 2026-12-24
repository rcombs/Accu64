"""Decode the #1010 and #1013 quiet ring prefix packet."""

import argparse
from collections import defaultdict
from pathlib import Path
from struct import Struct

try:
    from .check_icache_index_restart import cycles, launch_phase
except ImportError:
    from check_icache_index_restart import cycles, launch_phase

HEADER = Struct(">4s3I")
ROW = Struct(">30I")


def decode(raw):
    magic, version, count, test_id = HEADER.unpack_from(raw)
    if (magic, version) != (b"RUP1", 1) or test_id not in (1010, 1013):
        raise ValueError("Expected a #1010 or #1013 RUP1 packet")
    if count != 96 or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Incomplete reuse prefix schedule")
    timings = defaultdict(set)
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        order, length, phase, arm, flags, timing = words[:6]
        cell = i if i < 48 else 95 - i
        if (order, length, phase, arm) != (i // 48, 1 + cell // 12, cell // 2 % 6, cell % 2):
            raise ValueError(f"Unexpected scheduled visit at row {i}")
        if flags or cycles(words[23:29]) != timing or launch_phase(words[23:26], words[22]) != phase:
            raise ValueError(f"Invalid data or CPU-clock bracket at row {i} (flags {flags:#x})")
        timings[arm, length, phase].add(timing)
    return test_id, timings


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    test_id, timings = decode(args.packet.read_bytes())
    print(f"#{test_id}: CPU clocks by opening phase")
    print("length  arm          0    1    2    3    4    5")
    for length in range(1, 5):
        for arm, label in enumerate(("shifted", "conflicting")):
            values = ("..".join(map(str, sorted(timings[arm, length, phase]))) for phase in range(6))
            print(f"{length:6}  {label:11}  " + "  ".join(f"{value:>3}" for value in values))


if __name__ == "__main__":
    main()
