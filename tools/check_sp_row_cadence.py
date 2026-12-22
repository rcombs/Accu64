#!/usr/bin/env python3
"""Decode Accu64 #2534 and summarize matched SP DMA cadence contrasts."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
import struct

import scope_mailbox

ID = 2534
SOURCE = 0x540000
HEADER = struct.Struct(">4s7I")
ROW = struct.Struct(">52I")


def elapsed(later, earlier):
    return (later - earlier) & 0xffffffff


def subtract(a, b):
    return a[0] - b[1], a[1] - b[0]


@dataclass(frozen=True)
class Visit:
    order: int
    age: int
    phase: int
    cursor: int
    bank: int
    rows: int
    width: int
    stride: int
    failed: int
    edge: tuple
    refresh: int
    release: tuple
    opening: tuple
    initial_cause: int
    cause: tuple
    taps: tuple
    complete: int
    terminal: tuple

    @classmethod
    def read(cls, words):
        taps = words[36]
        if taps > 5:
            raise ValueError(f"invalid tap count {taps}")
        return cls(*words[:9], words[9:11], words[11], words[12:14], words[14:17], words[17],
                   words[18:21], tuple(tuple(words[i:i + 3]) for i in range(21, 21 + 3 * taps, 3)),
                   words[37], words[38:])

    @property
    def irq(self):
        return elapsed(self.cause[0], self.release[1]), elapsed(self.cause[2], self.release[0])

    @property
    def phase_group(self):
        return self.age, self.phase, self.order

    @property
    def geometry(self):
        return self.bank, self.rows, self.width, self.stride

    def cursor_progress(self, addr):
        row, column = divmod(addr - SOURCE, self.stride)
        return row * self.width + column


def read_packet(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated SRC1 header")
    magic, version, argument, failed, count, origin, h_sync, initial_ri = HEADER.unpack_from(raw)
    if (magic, version) != (b"SRC1", 1) or argument not in (0, 1):
        raise ValueError("unsupported SRC1 format or parameter")
    if len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("SRC1 length differs from declared visit count")
    return argument, failed, origin, h_sync, initial_ri, [
        Visit.read(row) for row in ROW.iter_unpack(raw[HEADER.size:])
    ]


def expected(argument):
    """The product of addressed launch settings and requested DMA controls."""
    for age in ((384, 1024) if argument else (384,)):
        for phase in (range(6) if argument else (0,)):
            for order in range(2):
                for bank in range(2):
                    for cursor in range(2):
                        yield age, phase, order, cursor, bank, 0, 0, 0
                        for rows in (33, 97):
                            for width in (8, 16):
                                for stride in (width, 1080, 2048):
                                    yield age, phase, order, cursor, bank, rows, width, stride


def span(values):
    return f"{min(a for a, _ in values)}..{max(b for _, b in values)}"


def spread(values):
    values = list(values)
    return f"{min(values)}..{max(values)}"


def summarize(visits, detail):
    windows = defaultdict(list)
    grouped = defaultdict(dict)
    terminal_errors = Counter()
    for visit in visits:
        terminal_errors[visit.failed] += 1
        if detail:
            print(f"visit {visit.phase_group} {visit.cursor} {visit.geometry}: "
                  f"flags={visit.failed:#x} edge={visit.edge} ri={visit.refresh:#x} "
                  f"age={elapsed(visit.release[0], visit.edge[1])} "
                  f"irq={visit.irq if visit.complete else None} terminal="
                  f"{' '.join(f'{word:08x}' for word in visit.terminal)} "
                  f"taps={[(elapsed(lo, visit.release[1]), hex(addr), elapsed(hi, visit.release[0])) for lo, addr, hi in visit.taps]}")
        if visit.complete:
            windows[visit.geometry + (visit.cursor,)].append(visit)
            grouped[visit.phase_group][(visit.cursor,) + visit.geometry] = visit.irq

    print("Visit flags:", {f"{flag:#x}": count for flag, count in sorted(terminal_errors.items())})
    print("bank rows bytes stride   observer  visits  IRQ Count     BUSY polls  cursor progress in bytes")
    for (bank, rows, width, stride, cursor), group in sorted(windows.items()):
        progress = []
        if cursor and stride:
            for tap in range(5):
                samples = [v.cursor_progress(v.taps[tap][1]) for v in group if len(v.taps) > tap]
                if samples:
                    progress.append(spread(samples))
        print(f"{('DMEM', 'IMEM')[bank]:4} {rows:4} {width:5} {stride:6} "
              f"{('Cause', 'cursor')[cursor]:>10} {len(group):7} "
              f"{span([v.irq for v in group]):>11} {spread(v.terminal[1] for v in group):>12} "
              f"{' '.join(progress)}")

    contrasts = defaultdict(list)
    for cases in grouped.values():
        for bank in range(2):
            for width in (8, 16):
                for stride in (width, 1080, 2048):
                    short, long = (0, bank, 33, width, stride), (0, bank, 97, width, stride)
                    if short in cases and long in cases:
                        contrasts["64 extra rows", bank, width, stride].append(subtract(cases[long], cases[short]))
                for rows in (33, 97):
                    packed = 0, bank, rows, width, width
                    for stride in (1080, 2048):
                        spaced = 0, bank, rows, width, stride
                        if packed in cases and spaced in cases:
                            contrasts["spaced minus packed", bank, rows, width, stride].append(
                                subtract(cases[spaced], cases[packed]))
    for label, windows in sorted(contrasts.items()):
        print(*label, span(windows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="raw.bin or mailbox.bin")
    parser.add_argument("--detail", action="store_true", help="include individual brackets and terminal words")
    parser.add_argument("--check", action="store_true", help="require a complete passing console mailbox")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        info = {}
        if raw.startswith(b"ASMB"):
            info, raw = scope_mailbox.decode(raw)
        argument, failed, origin, h_sync, refresh, visits = read_packet(raw)
        print(f"SRC1 parameter {argument}, {len(visits)} visits, flags {failed:#x}, origin {origin:#x}, "
              f"H_SYNC {h_sync}, initial RI {refresh:#x}")
        summarize(visits, args.detail)
        if args.check:
            seen = Counter(v.phase_group + (v.cursor,) + v.geometry for v in visits)
            if (info.get("id") != ID or info["parameter"] != argument or info["result"][0] != 8 or
                    not info["result"][2] <= info["result"][1] <= info["result"][3] or
                    failed or seen != Counter(expected(argument)) or any(v.failed or not v.complete for v in visits)):
                raise ValueError("expected a complete passing timing-match mailbox for #2534")
    except (OSError, ValueError, IndexError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
