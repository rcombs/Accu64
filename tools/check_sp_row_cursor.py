#!/usr/bin/env python3
"""Summarize Accu64 #2535 single-tap cursor, final-word and BUSY apertures."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
import struct

import scope_mailbox

ID = 2535
SOURCE = 0x540000
PRIMER_END = 0x540708
HEADER = struct.Struct(">4s7I")
TRIALS = {1: struct.Struct(">4B26I"), 2: struct.Struct(">4B19I2H8I")}
OBSERVERS = ("control", "cursor", "local", "busy")
SHAPES = ("packed-8", "page-8", "packed-16", "page-16", "dry")


def elapsed(later, earlier):
    return (later - earlier) & 0xffffffff


@dataclass(frozen=True)
class Trial:
    shape: int
    phase: int
    gap: int
    observer: int
    edge: tuple
    ri: int
    release: tuple
    opening: tuple
    tap: tuple
    cause: tuple
    post: tuple
    age: int
    terminal: tuple

    @classmethod
    def read(cls, words, version):
        common = (*words[:4], words[4:6], words[6], words[7:9], words[9:12], words[12:15], words[15:18])
        if version == 1:
            return cls(*common, (0, words[19], 0), 384, words[18:])
        post = words[18:21]
        return cls(*common, post, words[24], (words[21], post[1], words[22], words[23], *words[25:]))

    @property
    def opened(self):
        return elapsed(self.release[0], self.edge[1])

    @property
    def issue(self):
        return elapsed(self.tap[0], self.release[1]) if self.observer else 0

    @property
    def close(self):
        return elapsed(self.tap[2], self.release[0]) if self.observer else 0

    @property
    def width(self):
        return elapsed(self.tap[2], self.tap[0])

    @property
    def irq(self):
        return elapsed(self.cause[0], self.release[1]), elapsed(self.cause[2], self.release[0])

    @property
    def state(self):
        value = self.tap[1]
        if self.observer == 1:
            return "primer" if value == PRIMER_END else f"+{value - SOURCE:03x}"
        if self.observer == 2:
            if self.shape == 4:
                return "guard"
            width = 8 << (self.shape // 2)
            stride = 2048 if self.shape & 1 else width
            final = (0x54c3e89f + (SOURCE + stride + width - 4) * 0x6094a1f) & 0xffffffff
            return "final" if value == final else "guard"
        if self.observer == 3:
            if value & 4:
                return "busy"
            return "stopped" if value & 1 else "idle"
        return "no-read"

    @property
    def failed(self):
        return self.terminal[0]


def parse(data):
    if len(data) < HEADER.size:
        raise ValueError("short SCU1 header")
    magic, version, argument, count, failed, origin, hsync, ri = HEADER.unpack_from(data)
    layout = TRIALS.get(version)
    if magic != b"SCU1" or layout is None or len(data) != HEADER.size + layout.size * count:
        raise ValueError("unsupported SCU1 header or packet length")
    trials = [Trial.read(words, version) for words in layout.iter_unpack(data[HEADER.size:])]
    return (argument, failed, count, origin, hsync, ri), trials


def summarize(trials, detail):
    groups = defaultdict(list)
    for trial in trials:
        groups[trial.age, trial.shape, trial.observer].append(trial)
        if detail:
            print(f"{SHAPES[trial.shape]:9} {OBSERVERS[trial.observer]:7} phase {trial.phase} gap {trial.gap:2} "
                  f"age {trial.opened}/{trial.age} [{trial.issue},{trial.close}] width {trial.width:2} "
                  f"value {trial.tap[1]:08x} IRQ {trial.irq} flags {trial.failed:#x} "
                  f"end {' '.join(f'{v:08x}' for v in trial.terminal[1:])}")
    print("flags:", {f"{flag:#x}": count for flag, count in Counter(t.failed for t in trials).items()})
    for (age, shape, observer), group in sorted(groups.items()):
        print(age, SHAPES[shape], OBSERVERS[observer], f"({len(group)})",
              f"BANK flipped {sum(t.ri != t.post[1] for t in group)}")
        if not observer:
            print(f"  Count to BREAK {min(t.irq[0] for t in group)}..{max(t.irq[1] for t in group)}, "
                  f"RSP polls {sorted({t.terminal[2] for t in group})}")
            continue
        states = defaultdict(list)
        for trial in group:
            states[trial.state].append(trial)
        for name, samples in states.items():
            print(f"  {name:10} gap {min(t.gap for t in samples):2}..{max(t.gap for t in samples):2}  "
                  f"tap {min(t.issue for t in samples):2}..{max(t.close for t in samples):2}  "
                  f"width {min(t.width for t in samples):2}..{max(t.width for t in samples):2}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--detail", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a complete passing hardware mailbox")
    args = parser.parse_args()
    try:
        data = args.packet.read_bytes()
        info = {}
        if data.startswith(b"ASMB"):
            info, data = scope_mailbox.decode(data)
            print("mailbox row", info["result"])
        (argument, failed, count, origin, hsync, refresh), trials = parse(data)
        print(f"SCU1 parameter {argument}, {count} visits, flags {failed:#x}, "
              f"origin {origin:#x}, H_SYNC {hsync}, RI {refresh:#x}")
        summarize(trials, args.detail)
        if args.check:
            expected = {0: 80, 1: 1128, 2: 2208, 3: 2178}
            row = info.get("result", [])
            unique = {(t.age, t.shape, t.phase, t.observer, t.gap) for t in trials}
            if (info.get("id") != ID or info["parameter"] != argument or failed or
                    count != expected.get(argument) or len(unique) != count or
                    any(t.failed for t in trials) or row[0] != 8 or not row[2] <= row[1] <= row[3]):
                raise ValueError("expected a complete passing timing-match mailbox for #2535")
    except (ValueError, OSError, IndexError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
