#!/usr/bin/env python3
"""Read Accu64 #2538 SP register-reply captures and matched completion bounds."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
import struct

import scope_mailbox

ID = 2538
HEADER = struct.Struct(">4s7I")
ROWS = {1: struct.Struct(">76I"), 2: struct.Struct(">88I"), 3: struct.Struct(">94I")}
DIRECTIONS = ("dry", "incoming", "outgoing")
OBSERVERS = ("parked", "STATUS", "DRAM_ADDR", "MI_INTR")
COUNTS = {1: (13, 5), 2: (9, 3), 3: (9, 3)}
PERIODS = {1: (24, 72), 2: (24, 96), 3: (24, 96)}


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def span(values):
    return f"{min(values)}..{max(values)}"


@dataclass(frozen=True)
class Trial:
    direction: int
    observer: int
    phase: int
    start: int
    cadence: int
    failed: int
    terminal: tuple
    verify: tuple
    bank: tuple
    ri: int
    opening: tuple
    release: tuple
    busy: tuple
    idle: tuple
    post: tuple
    taps: tuple
    period: int
    tail: int
    first: tuple

    @classmethod
    def read(cls, words, version):
        count = COUNTS[version][words[4]]
        trace_at = {1: 20, 2: 32, 3: 35}[version]
        trace = words[trace_at:]
        verify = words[20:trace_at]
        return cls(*words[:6], words[6:20], verify, trace[:2], trace[2], trace[3:6], trace[6:8],
                   trace[8:11], trace[11:14], trace[14:17],
                   tuple(trace[i:i + 3] for i in range(17, 17 + 3 * count, 3)), PERIODS[version][words[4]],
                   words[34] if version == 3 else (378 if version == 1 else 292), trace[56:59])

    @property
    def age(self):
        return delta(self.release[0], self.bank[1])

    @property
    def duration(self):
        return (delta(self.busy[0], self.release[1]) if self.busy[2] else None,
                delta(self.idle[2], self.release[0]) if self.idle[2] else None)

    @property
    def delays(self):
        return [delta(hi, lo) for lo, _, hi in self.taps]


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated SRR1 header")
    magic, version, argument, count, failed, origin, hsync, refresh = HEADER.unpack_from(data)
    row = ROWS.get(version)
    if magic != b"SRR1" or row is None or len(data) != HEADER.size + row.size * count:
        raise ValueError("unsupported SRR1 version or length")
    return (argument, count, failed, origin, hsync, refresh), [
        Trial.read(words, version) for words in row.iter_unpack(data[HEADER.size:])
    ]


def summarize(trials, detail):
    groups = defaultdict(list)
    paired = {}
    for t in trials:
        groups[t.direction, t.observer, t.cadence].append(t)
        paired[t.phase, t.start, t.cadence, t.direction, t.observer, t.tail] = t
        if detail:
            print(f"{DIRECTIONS[t.direction]:8} {OBSERVERS[t.observer]:9} phase {t.phase} "
                  f"start {t.start} period {t.period} age {t.age} flags {t.failed:#x} "
                  f"end {t.duration} tail {t.tail} first "
                  f"{(delta(t.first[0],t.release[1]), t.first[1], delta(t.first[2],t.release[0])) if t.first else None} "
                  f"taps {[(delta(lo,t.release[1]), f'{val:08x}', delta(hi,lo)) for lo,val,hi in t.taps]} "
                  f"registers {' '.join(f'{word:08x}' for word in t.terminal)} "
                  f"verification {' '.join(f'{word:08x}' for word in t.verify)}")

    flags = Counter(t.failed for t in trials)
    print("flags:", {f"{flag:#x}": count for flag, count in sorted(flags.items())})
    print("direction / observer / period / visits / tap widths / completion / signed over parked")
    for (direction, observer, cadence), group in sorted(groups.items()):
        bounds = [t.duration for t in group if None not in t.duration]
        contrast = []
        for t in group:
            control = paired.get((t.phase, t.start, cadence, direction, 0, t.tail))
            if control is not None and None not in (*t.duration, *control.duration):
                lo, hi = t.duration
                parked_lo, parked_hi = control.duration
                contrast.extend((lo - parked_hi, hi - parked_lo))
        widths = [width for t in group for width in t.delays]
        print(f"{DIRECTIONS[direction]:8} {OBSERVERS[observer]:9} {group[0].period:3} {len(group):3} "
              f"{span(widths):>10} {span([v for pair in bounds for v in pair]) if bounds else 'unbound':>12} "
              f"{span(contrast) if contrast and observer else '-':>10}")


def sweep(trials):
    groups = defaultdict(list)
    for t in trials:
        groups[t.direction, t.observer, t.phase, t.start, t.cadence].append(t)
    cuts = {}
    for key, arm in groups.items():
        busy = [t for t in arm if t.first[1] & 4]
        clear = [t for t in arm if t.first[2] and not t.first[1] & 4]
        if busy and clear:
            cuts[key] = min(t.tail for t in clear)
            lower = max(delta(t.first[0], t.release[1]) for t in busy)
            upper = min(delta(t.first[2], t.release[0]) for t in clear)
            print(f"{DIRECTIONS[key[0]]:8} {OBSERVERS[key[1]]:9} phase {key[2]} start {key[3]} "
                  f"period {arm[0].period} first clear at cut {cuts[key]} bracket {lower}..{upper} Count")
    print("First clear cut minus matching parked cut:")
    for direction in (1, 2):
        for observer in (1, 2, 3):
            differences = Counter()
            for (d, o, phase, start, cadence), cut in cuts.items():
                control = cuts.get((d, 0, phase, start, cadence))
                if (d, o) == (direction, observer) and control is not None:
                    differences[cut - control] += 1
            print(DIRECTIONS[direction], OBSERVERS[observer], dict(sorted(differences.items())))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="raw.bin or mailbox.bin")
    parser.add_argument("--detail", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a passing console mailbox")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        info = {}
        if raw.startswith(b"ASMB"):
            info, raw = scope_mailbox.decode(raw)
            print("mailbox row", info["result"])
        (argument, count, failed, origin, hsync, refresh), trials = decode(raw)
        print(f"SRR1 parameter {argument}, {count} visits, flags {failed:#x}, "
              f"origin {origin:#x}, H_SYNC {hsync}, RI {refresh:#x}")
        summarize(trials, args.detail)
        if argument == 2:
            sweep(trials)
        if args.check:
            expected = {0: 48, 1: 288, 2: 576}
            row = info.get("result", [])
            unique = {(t.direction, t.observer, t.phase, t.start, t.cadence, t.tail) for t in trials}
            if (info.get("id") != ID or info["parameter"] != argument or failed or
                    count != expected.get(argument) or len(unique) != count or any(t.failed for t in trials) or
                    row[0] != 8 or not row[2] <= row[1] <= row[3]):
                raise ValueError("expected a complete passing timing-match mailbox for #2538")
    except (OSError, ValueError, IndexError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
