#!/usr/bin/env python3
"""Decode the #559 WRR1 single dependent-return sweep."""

import argparse
from collections import defaultdict
from pathlib import Path

from check_si_wr64_refresh import HEADER, ROWS, delta, half
from scope_mailbox import MAILBOX_MAGIC, decode


KINDS = {6: "status", 7: "sham", 8: "clock", 9: "dram", 10: "sham-clock"}
CLOCKS = {8, 10}


def read(path):
    raw = path.read_bytes()
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
        if mailbox["id"] != 559 or mailbox["parameter"] not in (0, 0x58, 0x5c, 0x60) or mailbox["status"]:
            raise ValueError("expected a #559 WRR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRR1 packet")
    head = HEADER.unpack_from(raw)
    layout = ROWS[2]
    if (head[0] != 0x57525231 or head[1] != 2 or head[6] != layout.size
            or len(raw) != HEADER.size + layout.size * head[3]):
        raise ValueError("invalid WRR1 framing")
    return head, list(layout.iter_unpack(raw[HEADER.size:]))


def ticks(row, begin, end):
    return 2 * delta(row[end], row[begin]) + half(row[end:end + 3]) - half(row[begin:begin + 3])


def shot(row):
    # Offer comes seven clocks after the first pre-store Count tap.
    return ticks(row, 32, 35) - 7


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true", help="print individual visits")
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        head, rows = read(args.packet)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"WRR1 /{head[2]:02x} {head[3]}/{head[4]} flags={head[5]:#x} elapsed={head[7]} Count "
          f"PC={head[9]:#010x} DPC={head[11]:#010x} RI={head[12]:#010x}")
    clocks = {(r[1], r[2], r[3], r[4]): r for r in rows if r[4] in CLOCKS}
    summaries = defaultdict(set)
    for r in rows:
        _, gap, phase, bank, kind, flags, _, pre = r[:8]
        if kind not in CLOCKS:
            clock = clocks.get((gap, phase, bank, 10 if kind == 7 else 8))
            opened = shot(clock) if clock and clock[35] else None
            closed = shot(r) if r[35] else None
            duration = closed - opened if opened is not None and closed is not None else None
            # SI_ERROR is tracked separately. Leave all other returned bits intact.
            value = r[38] if kind == 9 else r[38] & ~8
            summaries[(gap, kind)].add((opened, closed, duration, value))
            if args.rows or flags:
                guard = (2 * ((r[26] - head[11]) & 0xffffffff) + half(r[26:29])) % 6
                reference = (2 * ((r[29] - head[11]) & 0xffffffff) + half(r[29:32])) % 6
                print(f"gap={gap:3} {KINDS[kind]:5} phase={phase} bank={bank} guard-half/rcp={guard} "
                      f"return-phase={reference} guard-wait={ticks(r, 26, 29)} "
                      f"open={opened} close={closed} clocks={duration} "
                      f"raw={r[38]:#010x} prior={pre:#010x} flags={flags:#x}")
        elif flags:
            print(f"gap={gap} {KINDS[kind]} phase={phase} bank={bank} stamp={shot(r)} flags={flags:#x}")
    for (gap, kind), samples in sorted(summaries.items()):
        print(f"gap={gap:3} {KINDS[kind]:6}",
              " ".join(f"{opened}/{closed}/{duration}={value:#x}"
                       for opened, closed, duration, value in sorted(samples, key=str)))
    return int(args.check and (head[5] or head[3] != head[4]))


if __name__ == "__main__":
    raise SystemExit(main())
